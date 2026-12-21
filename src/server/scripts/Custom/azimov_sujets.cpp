/*
 * Azimov Online - Donjons avec sujets (façon retail « Follower Dungeons »)
 *
 * Le joueur choisit un rôle et un donjon dans la section « Donjon avec sujets » de l'outil donjons (addon).
 * Il est téléporté seul à l'entrée du donjon (mode normal ou héroïque, selon la ligne choisie) et le serveur complète le groupe avec 4 sujets PNJ :
 *   - joueur tank      -> soigneur + 3 DPS
 *   - joueur soigneur  -> tank + 3 DPS
 *   - joueur DPS       -> tank + soigneur + 2 DPS
 * Les sujets suivent le joueur, se battent avec lui (le tank prend les monstres, le soigneur soigne le plus blessé),
 * reviennent après chaque combat s'ils sont morts, et disparaissent quand le joueur quitte le donjon.
 * Les monstres combattus par les sujets sont attribués au joueur (SetLootRecipient) : butin, expérience et quêtes pour lui.
 *
 * Protocole addon (préfixe AZSUJ, chuchotement à soi-même) :
 *   client -> serveur : "AZSUJ_Q" (liste des donjons), "AZSUJ_E:<donjon>:<rôle>" (entrer ; rôle 0 tank, 1 soigneur, 2 DPS)
 *   serveur -> client : "L:<donjon>~<niv min>~<niv max>~<nom>~<difficulté>" (une ligne par donjon ; 0 normal, 1 héroïque), "F" (fin de liste), "M:<texte>",
 *                       "H:<entry>~<vie %>~<mana %>~<nom>" (état de chaque sujet, chaque seconde, pour les cadres de groupe)
 *
 * Réglages worldserver.conf :
 *   Azimov.Sujets.Actif (1), Azimov.Sujets.Degats (100 = 100 %), Azimov.Sujets.Soins (100)
 *   Par rôle (<Role> = Tank, Soigneur, Melee, Lanceur, Distance), en %, 100 par défaut :
 *     Azimov.Sujets.<Role>.Vie         : points de vie
 *     Azimov.Sujets.<Role>.Degats      : tous les dégâts infligés (mêlée, sorts, effets périodiques)
 *     Azimov.Sujets.<Role>.DegatsSubis : dégâts reçus
 *     Azimov.Sujets.<Role>.Mana        : mana maximum (sujets à mana : soigneur, lanceur, distance)
 *   Azimov.Sujets.RegenManaCombat (100) : vitesse de regain de mana en combat (100 = 1 % du mana max par demi-seconde)
 *   Azimov.Sujets.Menace (150) : le tank sujet garde au moins ce % de la plus forte menace des autres membres
 *   Azimov.Sujets.Skada (0) : essai, sujets « créés par » le joueur pour apparaître dans Skada / Recount
 *   Dans les donjons Azimov (Azimov.DonjonsAzimov), en % et EN PLUS des réglages ci-dessus :
 *     Azimov.Sujets.DonjonsAzimov.Vie / .Mana / .Degats / .DegatsSubis / .Soins (100) : tous les sujets
 *     Azimov.Sujets.DonjonsAzimov.<Role>.Vie / .Degats / .DegatsSubis (100 ; Tank.DegatsSubis : 80 par défaut,
 *       ancienne clé Azimov.Sujets.Tank.DegatsSubisDonjonsAzimov encore lue si la nouvelle est absente)
 *     Azimov.Sujets.DonjonsAzimov.Menace (= Azimov.Sujets.Menace si absent)
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "LFGMgr.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellDefines.h"
#include "TemporarySummon.h"
#include "ThreatManager.h"
#include "Timer.h"
#include "Util.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// Les sujets sont invoqués en gardiens alliés du joueur (même type d'unité que ses serviteurs, comme le
// dragonnet) et suivent avec le suivi des familiers du cœur.
static SummonPropertiesEntry const s_sujetProps = { 0, SUMMON_CATEGORY_ALLY, 0, int32(SummonTitle::Guardian), 0, 0 };


namespace
{
    char const* ADDON_PREFIX = "AZSUJ";

    enum AzRole : uint8
    {
        ROLE_TANK = 0,
        ROLE_HEAL = 1,
        ROLE_DPS  = 2
    };

    enum AzSujetNpc : uint32
    {
        NPC_SUJET_TANK   = 990001,    // Commandant Thorne
        NPC_SUJET_HEAL   = 990002,    // Sœur Elyna
        NPC_SUJET_MELEE  = 990003,    // Kael l'Ombre
        NPC_SUJET_CASTER = 990004,    // Archimage Selvar
        NPC_SUJET_RANGED = 990005     // Chaman Torvak
    };

    enum AzSujetSpell : uint32
    {
        SPELL_HEAL      = 2061,   // Soins rapides (montant imposé)
        SPELL_FIREBALL  = 133,    // Boule de feu (dégâts imposés, effet 0). Avant : Éclair de givre 116, dont les dégâts
                                  // sont l'effet 1 -> la valeur imposée remplaçait le ralentissement et les dégâts restaient ~100
        SPELL_THUNDER_CLAP = 6343,  // Coup de tonnerre (tank, zone 8 m, dégâts = effet 0)
        SPELL_SHIELD_SLAM  = 23922, // Heurt de bouclier (tank, dégâts = effet 1)
        SPELL_HEROIC_STRIKE = 78,   // Frappe héroïque (n'est plus utilisée : dégâts recalculés sur la PA -> ~8 dégâts)
        SPELL_SINISTER_NPC  = 71145, // Attaque pernicieuse (version PNJ, dégâts = effet 0, sans points de combo)
        SPELL_EVISCERATE_NPC = 60008, // Éviscération (version PNJ, dégâts = effet 0, sans points de combo)
        SPELL_LIGHTNING = 403,    // Éclair (dégâts imposés)
        SPELL_SMITE     = 585,    // Châtiment (dégâts imposés)
        SPELL_DRINK     = 430,    // Boisson (visuel : le sujet s'assoit et boit)
        SPELL_REZ       = 2006,   // Résurrection (le joueur reçoit la demande habituelle)
        SPELL_RENEW     = 139,    // Rénovation (soin sur la durée, montant par tick imposé ; script du prêtre ignoré pour un PNJ)
        SPELL_PW_SHIELD = 17,     // Mot de pouvoir : Bouclier (absorption imposée ; pose Âme affaiblie 6788 via le script du prêtre)
        SPELL_WEAKENED_SOUL = 6788,
        SPELL_RIGHTEOUS_FURY = 25780, // Fureur vertueuse (buff permanent du tank sujet, comme le paladin)
        SPELL_TAUNT          = 355,   // Provocation (tank : monstre qui frappe un autre membre, toutes les 8 s)
        SPELL_CHALLENGING_SHOUT = 1161 // Cri de défi (tank : 2 monstres ou plus à 10 m sur d'autres membres, toutes les 30 s)
    };

    struct AzSujetGroup
    {
        uint32 dungeon = 0;
        uint32 map = 0;
        uint8  role = ROLE_DPS;
        bool   pending = false;                   // téléportation en cours vers le donjon
        std::vector<uint32> entries;              // sujets voulus
        std::vector<ObjectGuid> guids;            // sujets en jeu (même ordre)
    };

    std::mutex s_lock;
    std::unordered_map<ObjectGuid::LowType, AzSujetGroup> s_groups;

    // Nom du rôle d'un sujet dans worldserver.conf (Azimov.Sujets.<Role>.Vie / .Degats / .DegatsSubis)
    char const* RoleKey(uint32 entry)
    {
        switch (entry)
        {
            case NPC_SUJET_TANK:   return "Tank";
            case NPC_SUJET_HEAL:   return "Soigneur";
            case NPC_SUJET_MELEE:  return "Melee";
            case NPC_SUJET_CASTER: return "Lanceur";
            case NPC_SUJET_RANGED: return "Distance";
            default:               return nullptr;
        }
    }

    float RolePct(Unit const* unit, char const* setting)
    {
        if (!unit || unit->GetTypeId() != TYPEID_UNIT)
            return 1.0f;
        char const* role = RoleKey(unit->GetEntry());
        if (!role)
            return 1.0f;
        return float(std::max(0, sConfigMgr->GetIntDefault(std::string("Azimov.Sujets.") + role + "." + setting, 100))) / 100.0f;
    }

    // Donjons customs Azimov (Azimov.DonjonsAzimov = liste de maps séparées par des virgules, 1402 par défaut ;
    // même clé que le butin du monde)
    bool IsAzimovDungeon(uint32 mapId)
    {
        std::string const list = sConfigMgr->GetStringDefault("Azimov.DonjonsAzimov", "1402");
        for (std::string_view token : Trinity::Tokenize(list, ',', false))
        {
            std::string const value(token);
            if (std::strtoul(value.c_str(), nullptr, 10) == mapId)
                return true;
        }
        return false;
    }

    // Le sujet est-il dans un donjon Azimov ?
    bool InAzimovDungeon(Unit const* unit)
    {
        return unit && unit->GetTypeId() == TYPEID_UNIT && RoleKey(unit->GetEntry()) && IsAzimovDungeon(unit->GetMapId());
    }

    // Réglage « tous les sujets » dans les donjons Azimov : Azimov.Sujets.DonjonsAzimov.<setting> (100 % par défaut)
    float DonjonAllPct(Unit const* unit, char const* setting)
    {
        if (!InAzimovDungeon(unit))
            return 1.0f;
        return float(std::max(0, sConfigMgr->GetIntDefault(std::string("Azimov.Sujets.DonjonsAzimov.") + setting, 100))) / 100.0f;
    }

    // Réglage par rôle dans les donjons Azimov : Azimov.Sujets.DonjonsAzimov.<Role>.<setting> (100 % par défaut ;
    // Tank.DegatsSubis = 80 % par défaut, ou l'ancienne clé Azimov.Sujets.Tank.DegatsSubisDonjonsAzimov)
    float DonjonRolePct(Unit const* unit, char const* setting)
    {
        if (!InAzimovDungeon(unit))
            return 1.0f;
        char const* role = RoleKey(unit->GetEntry());
        int32 def = 100;
        if (unit->GetEntry() == NPC_SUJET_TANK && std::string(setting) == "DegatsSubis")
            def = sConfigMgr->GetIntDefault("Azimov.Sujets.Tank.DegatsSubisDonjonsAzimov", 80);
        return float(std::max(0, sConfigMgr->GetIntDefault(std::string("Azimov.Sujets.DonjonsAzimov.") + role + "." + setting, def))) / 100.0f;
    }

    // Les deux à la fois (tous les sujets × rôle)
    float DonjonPct(Unit const* unit, char const* setting)
    {
        return DonjonAllPct(unit, setting) * DonjonRolePct(unit, setting);
    }

    bool Enabled()
    {
        return sConfigMgr->GetBoolDefault("Azimov.Sujets.Actif", true);
    }

    void Send(Player* player, std::string const& text)
    {
        player->WhisperAddon(text, ADDON_PREFIX, player);
    }

    void Message(Player* player, std::string const& text)
    {
        Send(player, "M:" + text);
    }

    std::vector<uint32> EntriesFor(uint8 role)
    {
        switch (role)
        {
            case ROLE_TANK: return { NPC_SUJET_HEAL, NPC_SUJET_MELEE, NPC_SUJET_CASTER, NPC_SUJET_RANGED };
            case ROLE_HEAL: return { NPC_SUJET_TANK, NPC_SUJET_MELEE, NPC_SUJET_CASTER, NPC_SUJET_RANGED };
            default:        return { NPC_SUJET_TANK, NPC_SUJET_HEAL, NPC_SUJET_MELEE, NPC_SUJET_CASTER };
        }
    }

    float AngleFor(uint32 entry)
    {
        switch (entry)
        {
            case NPC_SUJET_TANK:   return 0.0f;           // devant
            case NPC_SUJET_HEAL:   return float(M_PI);    // derrière
            case NPC_SUJET_MELEE:  return float(M_PI) / 2.0f;
            case NPC_SUJET_CASTER: return float(M_PI) * 0.75f;
            default:               return float(M_PI) * 1.25f;
        }
    }

    // Uniquement les cartes de donjon à 5 : écarte les raids que le DBC range parmi les donjons
    // (ailes LFR de l'Âme des dragons : « Le siège du temple du Repos du ver », « La chute d'Aile de mort »)
    bool IsFiveManDungeon(uint32 mapId)
    {
        MapEntry const* map = sMapStore.LookupEntry(mapId);
        return map && map->IsDungeon() && !map->IsRaid();
    }

    // Donjons proposés au joueur : donjons normaux et héroïques de l'outil, à son niveau, avec une entrée connue
    bool IsOffered(lfg::LFGDungeonData const* d, uint8 level)
    {
        return d && d->type == lfg::LFG_TYPE_DUNGEON && !d->seasonal
            && (d->difficulty == DUNGEON_DIFFICULTY_NORMAL || d->difficulty == DUNGEON_DIFFICULTY_HEROIC)
            && (d->x != 0.0f || d->y != 0.0f) && level >= d->minlevel && level <= d->maxlevel
            && IsFiveManDungeon(d->map);
    }

    void SendList(Player* player)
    {
        uint8 level = player->getLevel();
        for (LFGDungeonEntry const* entry : sLFGDungeonStore)
            if (lfg::LFGDungeonData const* d = sLFGMgr->GetLFGDungeon(entry->ID))
                if (IsOffered(d, level))
                    Send(player, "L:" + std::to_string(d->id) + "~" + std::to_string(d->minlevel) + "~" + std::to_string(d->maxlevel) + "~" + d->name + "~" + std::to_string(d->difficulty));
        Send(player, "F");
    }

    // Faction des sujets : celle de la capitale du camp du joueur (Hurlevent 11 / Orgrimmar 85), comme un garde ou
    // un PNJ d'escorte. Avec la faction du joueur lui-même (gabarit « joueur »), le client refusait de les aider :
    // soins et buffs partaient sur le joueur au lieu du sujet ciblé.
    uint32 SujetFaction(Player* player)
    {
        return player->GetTeam() == ALLIANCE ? 11 : 85;
    }

    // Place les sujets manquants (ou morts) autour du joueur. Le joueur doit être dans le donjon du groupe.
    // Niveau du joueur + statistiques de ce niveau + points de vie par rôle (Azimov.Sujets.<Role>.Vie)
    void ApplySujetLevel(Creature* sujet, uint8 level)
    {
        sujet->SetLevel(level);
        sujet->UpdateLevelDependantStats();
        if (float vie = RolePct(sujet, "Vie") * DonjonPct(sujet, "Vie"); vie != 1.0f)
        {
            uint32 health = std::max<uint32>(1, uint32(float(sujet->GetCreateHealth()) * vie));
            sujet->SetCreateHealth(health);
            sujet->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, float(health));
            sujet->UpdateMaxHealth();
        }
        // Azimov 18/12 : mana par rôle (Azimov.Sujets.<Role>.Mana, + DonjonsAzimov) — base du jeu × ModMana × réglage
        if (float mana = RolePct(sujet, "Mana") * DonjonPct(sujet, "Mana"); mana != 1.0f && sujet->GetPowerType() == POWER_MANA)
        {
            CreatureTemplate const* cInfo = sujet->GetCreatureTemplate();
            sujet->SetStatPctModifier(UNIT_MOD_MANA, BASE_PCT, cInfo->ModMana * cInfo->ModManaExtra * mana);
            sujet->UpdateMaxPower(POWER_MANA);
            sujet->SetFullPower(POWER_MANA);
        }
    }

    void EnsureFollowers(Player* player)
    {
        std::vector<std::pair<size_t, uint32>> missing;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto itr = s_groups.find(player->GetGUID().GetCounter());
            if (itr == s_groups.end() || itr->second.map != player->GetMapId())
                return;
            AzSujetGroup& g = itr->second;
            g.guids.resize(g.entries.size());
            for (size_t i = 0; i < g.entries.size(); ++i)
            {
                Creature* c = g.guids[i].IsEmpty() ? nullptr : ObjectAccessor::GetCreature(*player, g.guids[i]);
                // Gardiens : le cœur les retire du joueur (m_Controlled) quand il change de map ou est téléporté
                // loin (ascenseur des Salles de l'Origine, mort…) et les fait disparaître juste après ; ils sont
                // encore « vivants » à cet instant -> on les compte comme manquants pour les réinvoquer tout de suite.
                if (!c || !c->IsAlive() || player->m_Controlled.find(c) == player->m_Controlled.end())
                {
                    if (c)
                        c->DespawnOrUnsummon();
                    missing.emplace_back(i, g.entries[i]);
                }
            }
        }

        for (auto const& m : missing)
        {
            Position pos = player->GetPosition();
            player->MovePositionToFirstCollision(pos, 2.5f, AngleFor(m.second));
            SummonCreatureExtraArgs args;
            args.SummonProperties = &s_sujetProps;
            args.Summoner = player;
            TempSummon* sujet = player->GetMap()->SummonCreature(m.second, pos, args);
            if (sujet)
                sujet->SetTempSummonType(TEMPSUMMON_MANUAL_DESPAWN);   // ne disparaît pas à la mort
            if (!sujet)
            {
                TC_LOG_ERROR("server.azimov", "Sujets : impossible de faire apparaître le sujet %u (SQL des sujets passé ?)", m.second);
                continue;
            }
            // Pas de SetOwnerGUID : le client 4.3.4 plante sur un PNJ « invoqué par » le joueur qui n'est pas un familier.
            // Option d'essai Azimov.Sujets.Skada = 1 : « créé par » le joueur seulement (comme un totem ou un gardien),
            // pour que le journal de combat marque le sujet comme « à moi » et que Skada / Recount compte ses dégâts et soins.
            if (sConfigMgr->GetBoolDefault("Azimov.Sujets.Skada", false))
                sujet->SetCreatorGUID(player->GetGUID());
            sujet->SetFaction(SujetFaction(player));
            // Les modèles copiés (PNJ de ville) ont souvent IMMUNE_TO_PC / IMMUNE_TO_NPC dans unit_flags :
            // le joueur ne pouvait ni soigner ni améliorer ses sujets (IsValidAssistTarget refuse une cible immunisée aux joueurs)
            sujet->SetImmuneToPC(false);
            sujet->SetImmuneToNPC(false);
            ApplySujetLevel(sujet, player->getLevel());
            sujet->SetFullHealth();
            sujet->SetPower(POWER_MANA, sujet->GetMaxPower(POWER_MANA));
            sujet->FollowTarget(player);

            std::lock_guard<std::mutex> guard(s_lock);
            auto itr = s_groups.find(player->GetGUID().GetCounter());
            if (itr != s_groups.end() && m.first < itr->second.guids.size())
                itr->second.guids[m.first] = sujet->GetGUID();
        }
    }

    // Téléportation sur la même carte (appareil de transit de la Fin des temps, téléporteurs de donjon…) :
    // le cœur ne déplace que le familier. Les sujets restés loin ne « réfléchissent » plus (les cellules sans
    // joueur ne sont pas mises à jour), donc RejoinIfStuck ne se déclenche jamais : on les ramène ici.
    // Appelé à chaque UpdateZone, donc à la fin de chaque téléportation proche (HandleMoveTeleportAck).
    void RecallFollowers(Player* player)
    {
        if (!player->IsAlive() || player->GetTransport() || player->GetVehicle())
            return;

        std::vector<ObjectGuid> guids;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto itr = s_groups.find(player->GetGUID().GetCounter());
            if (itr == s_groups.end() || itr->second.map != player->GetMapId())
                return;
            guids = itr->second.guids;
        }

        for (ObjectGuid const& guid : guids)
        {
            if (guid.IsEmpty())
                continue;
            Creature* sujet = ObjectAccessor::GetCreature(*player, guid);
            if (!sujet || !sujet->IsAlive() || sujet->GetMap() != player->GetMap())
                continue;   // absent ou mort : EnsureFollowers s'en occupe hors combat
            if (sujet->GetDistance(player) <= 60.0f)
                continue;

            float angle = player->GetOrientation() + AngleFor(sujet->GetEntry());
            float x = player->GetPositionX() + 1.5f * std::cos(angle);
            float y = player->GetPositionY() + 1.5f * std::sin(angle);
            if (!player->IsWithinLOS(x, y, player->GetPositionZ() + 1.0f))
            {
                x = player->GetPositionX();
                y = player->GetPositionY();
            }
            sujet->CombatStop(true);
            sujet->NearTeleportTo(x, y, player->GetPositionZ() + 0.5f, player->GetOrientation());
            sujet->GetMotionMaster()->Clear();
            sujet->FollowTarget(player);
        }
    }

    void Enter(Player* player, uint32 dungeonId, uint8 role)
    {
        if (!Enabled())
        {
            Message(player, "Les donjons avec sujets sont désactivés.");
            return;
        }
        if (role > ROLE_DPS)
            role = ROLE_DPS;

        lfg::LFGDungeonData const* d = sLFGMgr->GetLFGDungeon(dungeonId);
        if (!IsOffered(d, player->getLevel()))
        {
            Message(player, "Ce donjon n'est pas disponible à ton niveau.");
            return;
        }
        if (player->GetGroup())
        {
            Message(player, "Quitte ton groupe pour partir avec des sujets.");
            return;
        }
        if (player->IsInCombat() || !player->IsAlive() || player->IsInFlight())
        {
            Message(player, "Impossible pour le moment (combat, mort ou vol).");
            return;
        }

        if (player->GetMapId() == d->map && player->GetMap()->GetDifficulty() != Difficulty(d->difficulty))
        {
            Message(player, "Tu es déjà dans ce donjon dans un autre mode : sors d'abord pour changer de mode.");
            return;
        }

        std::vector<ObjectGuid> anciens;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            AzSujetGroup& g = s_groups[player->GetGUID().GetCounter()];
            // Même donjon, même rôle, déjà dedans : on garde les sujets en place (EnsureFollowers ne fait venir que
            // les absents). Avant, la liste était vidée à chaque clic -> un nouveau groupe par clic, les anciens restaient.
            bool memeGroupe = g.map == d->map && g.role == role && !g.entries.empty() && player->GetMapId() == d->map;
            if (!memeGroupe)
            {
                anciens = g.guids;
                g.guids.clear();
            }
            g.dungeon = d->id;
            g.map = d->map;
            g.role = role;
            g.entries = EntriesFor(role);
            g.pending = player->GetMapId() != d->map;
        }
        for (ObjectGuid const& guid : anciens)
            if (Creature* c = ObjectAccessor::GetCreature(*player, guid))
                c->DespawnOrUnsummon();

        if (player->GetMapId() == d->map)
        {
            // Déjà dans le donjon : on (re)fait seulement venir les sujets
            EnsureFollowers(player);
            Message(player, "Tes sujets te rejoignent.");
            return;
        }

        player->SetDungeonDifficulty(Difficulty(d->difficulty));   // normal ou héroïque selon la ligne choisie
        player->SendDungeonDifficulty(false);
        if (!player->TeleportTo(d->map, d->x, d->y, d->z, d->o))
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_groups.erase(player->GetGUID().GetCounter());
            Message(player, "La téléportation vers le donjon a échoué.");
            return;
        }
        Message(player, "En route pour " + d->name + " avec tes sujets !");
    }

    int32 ScaledAmount(Creature* me, float perLevelSquared, char const* configKey)
    {
        float level = float(me->getLevel());
        float pct = float(sConfigMgr->GetIntDefault(configKey, 100)) / 100.0f;
        if (std::string(configKey) == "Azimov.Sujets.Soins")
            pct *= DonjonAllPct(me, "Soins");          // donjons Azimov (les dégâts passent par azimov_sujets_damage)
        return std::max(1, int32((level * level * perLevelSquared + 30.0f) * pct));
    }
}

// IA commune des sujets
struct npc_azimov_sujet : public ScriptedAI
{
    npc_azimov_sujet(Creature* creature) : ScriptedAI(creature), _thinkTimer(500), _summonTimer(5000), _drinking(false), _statusTimer(0)
    {
        // Les sujets ne doivent jamais passer sous le contrôle d'un monstre (Totem de charme du Contrôleur perdu
        // dans le temps, Salles des Sethekk : sujet « Inconnu », impossible à cibler ou à soigner) ni être rétrécis.
        for (uint32 aura : { SPELL_AURA_MOD_CHARM, SPELL_AURA_AOE_CHARM, SPELL_AURA_MOD_POSSESS, SPELL_AURA_MOD_SCALE })
            me->ApplySpellImmune(0, IMMUNITY_STATE, aura, true);
        me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_CHARM, true);
        me->ApplySpellImmune(0, IMMUNITY_ID, 35013, true);   // Rétrécir (Contrôleur perdu dans le temps) : -dégâts
    }

    Player* Owner() const
    {
        TempSummon const* summon = me->ToTempSummon();
        return summon ? ObjectAccessor::GetPlayer(*me, summon->GetSummonerGUID()) : nullptr;
    }

    // Ce sujet fait-il partie du groupe actuel du joueur ? (sinon c'est un doublon ou un reste d'un ancien groupe)
    bool InGroup(Player* owner) const
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto itr = s_groups.find(owner->GetGUID().GetCounter());
        if (itr == s_groups.end())
            return false;
        std::vector<ObjectGuid> const& guids = itr->second.guids;
        return std::find(guids.begin(), guids.end(), me->GetGUID()) != guids.end();
    }

    bool IsTank() const { return me->GetEntry() == NPC_SUJET_TANK; }
    bool IsHealer() const { return me->GetEntry() == NPC_SUJET_HEAL; }
    bool IsCaster() const { return me->GetEntry() == NPC_SUJET_CASTER || me->GetEntry() == NPC_SUJET_RANGED; }

    // Membres du groupe : le joueur et ses sujets vivants
    std::vector<Unit*> Party(Player* owner) const
    {
        std::vector<Unit*> party;
        party.push_back(owner);
        // Familier du joueur (chasseur, démoniste…) : il fait partie du groupe (soins, menace, cibles)
        if (Pet* pet = owner->GetPet())
            if (pet->IsAlive() && pet->IsInMap(me))
                party.push_back(pet);
        std::lock_guard<std::mutex> guard(s_lock);
        auto itr = s_groups.find(owner->GetGUID().GetCounter());
        if (itr != s_groups.end())
            for (ObjectGuid const& guid : itr->second.guids)
                if (!guid.IsEmpty())
                    if (Creature* c = ObjectAccessor::GetCreature(*me, guid))
                        if (c->IsAlive())
                            party.push_back(c);
        return party;
    }

    bool CanFight(Unit* target) const
    {
        return target && target->IsAlive() && me->IsValidAttackTarget(target) && target->GetTypeId() != TYPEID_PLAYER;
    }

    // Cible : celle du joueur, sinon un monstre qui attaque le groupe
    // Joueur prisonnier (Tombeau de givre, Entoilage, cocon, bloc de glace…) : ces prisons sont des PNJ
    // ennemis invoqués sur lui qu'il faut détruire. On cherche un PNJ invoqué attaquable à 4 m de lui, hors boss.
    Unit* FindPrison(Player* owner) const
    {
        if (!owner->IsAlive())
            return nullptr;
        bool prisonnier = owner->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_ROOT)
            || owner->HasAuraType(SPELL_AURA_MOD_STUN) || owner->HasAuraType(SPELL_AURA_MOD_ROOT)
            || owner->HasAuraType(SPELL_AURA_MOD_PACIFY) || owner->HasAuraType(SPELL_AURA_MOD_PACIFY_SILENCE);
        if (!prisonnier)
            return nullptr;

        std::list<Unit*> proches;
        Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(owner, me, 4.0f);
        Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(owner, proches, check);
        Cell::VisitAllObjects(owner, searcher, 4.0f);

        Unit* best = nullptr;
        for (Unit* u : proches)
        {
            Creature* c = u->ToCreature();
            if (!c || !CanFight(c) || c->IsDungeonBoss() || c->isWorldBoss())
                continue;
            // une prison est invoquée par un sort, ne bouge pas et n'attaque personne
            // (un monstre ordinaire qui dort à côté du joueur ne doit pas être tiré)
            if (!c->IsSummon() || c->GetVictim() || c->isMoving())
                continue;
            if (!best || owner->GetDistance(c) < owner->GetDistance(best))
                best = c;
        }
        return best;
    }

    Unit* PickEnemy(Player* owner, std::vector<Unit*> const& party) const
    {
        if (Unit* prison = FindPrison(owner))
            return prison;
        if (Unit* v = owner->GetVictim())
            if (CanFight(v) && v->IsInCombat())
                return v;
        // Tir à distance (chasseur…) ou sorts : pas de « victime » au corps à corps -> cible sélectionnée du joueur
        if (owner->IsInCombat())
            if (Unit* sel = owner->GetSelectedUnit())
                if (sel != me && CanFight(sel) && sel->IsInCombat() && me->IsWithinDistInMap(sel, 60.0f))
                    return sel;
        // Cible du familier
        if (Pet* pet = owner->GetPet())
            if (Unit* v = pet->GetVictim())
                if (CanFight(v) && v->IsInCombat() && me->IsWithinDistInMap(v, 60.0f))
                    return v;
        Unit* best = nullptr;
        float bestDist = 0.0f;
        for (Unit* member : party)
            for (Unit* attacker : member->getAttackers())
                if (CanFight(attacker))
                {
                    float dist = me->GetDistance(attacker);
                    if (!best || dist < bestDist)
                    {
                        best = attacker;
                        bestDist = dist;
                    }
                }
        if (!best && me->GetVictim() && CanFight(me->GetVictim()) && me->GetVictim()->IsInCombat())
            best = me->GetVictim();
        return best;
    }

    // Mana : jamais à sec. En combat +1 % par demi-seconde (× Azimov.Sujets.RegenManaCombat %) ; hors combat, si le joueur ne bouge pas,
    // le sujet s'assoit et boit (+8 % par demi-seconde) jusqu'à être plein. La boisson ne se consomme pas.
    void RegenMana(Player* owner, bool inCombat)
    {
        int32 maxMana = me->GetMaxPower(POWER_MANA);
        if (maxMana <= 0)
            return;

        if (inCombat)
        {
            StopDrinking();
            if (me->GetPower(POWER_MANA) < maxMana)
                me->ModifyPower(POWER_MANA, std::max(1, int32(int64(maxMana) * std::max(0, sConfigMgr->GetIntDefault("Azimov.Sujets.RegenManaCombat", 100)) / 10000)));
            return;
        }

        bool needMana = me->GetPower(POWER_MANA) < maxMana;
        if (needMana && !owner->isMoving() && me->IsWithinDistInMap(owner, 8.0f))
        {
            if (!_drinking)
            {
                _drinking = true;
                me->GetMotionMaster()->Clear();
                me->StopMoving();
                me->CastSpell(me, SPELL_DRINK, true);
                me->SetStandState(UNIT_STAND_STATE_SIT);
            }
            me->ModifyPower(POWER_MANA, std::max(1, maxMana * 8 / 100));
        }
        else
            StopDrinking();
    }

    void StopDrinking()
    {
        if (!_drinking)
            return;
        _drinking = false;
        me->RemoveAurasDueToSpell(SPELL_DRINK);
        me->SetStandState(UNIT_STAND_STATE_STAND);
    }

    // Ascenseur, téléporteur, chute, sujet passé sous le sol : trop loin ou trop haut/bas -> il rejoint le joueur.
    // L'écart doit durer 3 s hors combat, 5 s en combat (un simple dénivelé ou un joueur qui court devant
    // ne doit pas le faire clignoter). Jamais pendant que le joueur est sur un transport en mouvement.
    // Appelé à chaque réflexion, en combat aussi (boss du Donjon d'Utgarde : sujets passés hors de la carte).
    bool RejoinIfStuck(Player* owner)
    {
        bool tooFar = false;
        bool underFloor = false;
        // joueur sur un véhicule (Slipstream de la Cime du Vortex…) : on attend qu'il descende
        if (!owner->GetTransport() && !owner->GetVehicle() && !_drinking)
        {
            float dz = std::fabs(me->GetPositionZ() - owner->GetPositionZ());
            float dist = me->GetDistance(owner);
            tooFar = dist > 60.0f || (dz > 15.0f && me->GetDistance2d(owner) < 25.0f && !owner->IsFalling());

            // Sujet passé sous le sol (Salles de Foudre, ponts, plateformes…) :
            //  - aucun sol trouvé sous lui (vide sous la carte),
            //  - ou plus de 4 m sous le joueur, proche, sans ligne de vue,
            //  - ou il tombe depuis plus de 2 s.
            // Jamais juste après un sauvetage (sinon boucle de téléportation = sujets qui clignotent),
            // ni quand le sujet est déjà à côté du joueur.
            float below = owner->GetPositionZ() - me->GetPositionZ();
            if (_rescueCooldown == 0 && !owner->IsFalling() && dist > 5.0f && dist < 60.0f && below > 2.0f)
            {
                float floor = me->GetMap()->GetHeight(me->GetPhaseShift(), me->GetPositionX(), me->GetPositionY(),
                    me->GetPositionZ() + 2.0f, true, 100.0f);
                if (floor <= INVALID_HEIGHT)
                    underFloor = true;
                else if (below > 4.0f && me->GetDistance2d(owner) < 30.0f && !me->IsWithinLOSInMap(owner))
                    underFloor = true;
                // Tombé du balcon / de la corniche dans une salle ouverte (ligne de vue conservée)
                else if (below > 3.5f && me->GetDistance2d(owner) < 30.0f)
                    underFloor = true;
            }
            _fallTime = (me->IsFalling() && _rescueCooldown == 0) ? _fallTime + 500 : 0;
            if (_fallTime >= 2000)
                underFloor = true;
        }
        if (_rescueCooldown)
            _rescueCooldown = _rescueCooldown > 500 ? _rescueCooldown - 500 : 0;
        _farTime = (tooFar || underFloor) ? _farTime + 500 : 0;
        bool fight = me->IsInCombat() || owner->IsInCombat();
        uint32 threshold = underFloor ? 1500u : (fight ? 5000u : 3000u);
        if (_farTime < threshold)
            return false;

        _fallTime = 0;
        _rescueCooldown = 6000;
        if (underFloor && me->GetVictim())
            me->AttackStop();

        _farTime = 0;
        // À la hauteur exacte du joueur : MovePositionToFirstCollision recalculait le sol et, dans les donjons
        // à étages (Monastère écarlate…), posait le sujet à l'étage du dessous -> encore « trop loin » ->
        // nouvelle téléportation toutes les 3 s (sujets qui clignotent)
        float angle = owner->GetOrientation() + AngleFor(me->GetEntry());
        float x = owner->GetPositionX() + 1.5f * std::cos(angle);
        float y = owner->GetPositionY() + 1.5f * std::sin(angle);
        if (!owner->IsWithinLOS(x, y, owner->GetPositionZ() + 1.0f))
        {
            x = owner->GetPositionX();
            y = owner->GetPositionY();
        }
        me->NearTeleportTo(x, y, owner->GetPositionZ() + 0.5f, owner->GetOrientation());
        me->GetMotionMaster()->Clear();
        return true;
    }

    void FollowOwner(Player* owner)
    {
        if (me->GetVictim())
            me->AttackStop();

        // Même suivi que le dragonnet / le familier
        if (me->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
            me->FollowTarget(owner);
    }

    void Engage(Unit* enemy)
    {
        ClaimForOwner(enemy);
        if (me->GetVictim() == enemy)
            return;
        if (IsCaster() || IsHealer())
        {
            me->Attack(enemy, false);
            me->GetMotionMaster()->MoveChase(enemy, 20.0f);
        }
        else
            AttackStart(enemy);
    }

    // Le monstre revient au joueur (butin, expérience, crédit de quête) même si un sujet frappe en premier
    void ClaimForOwner(Unit* enemy)
    {
        if (Creature* c = enemy->ToCreature())
            if (!c->hasLootRecipient())
                if (Player* owner = Owner())
                    c->SetLootRecipient(owner);
    }

    // Le tank garde la menace : tout monstre qui frappe un membre du groupe (le tank compris) lui donne
    // au moins Azimov.Sujets.Menace % (150 par défaut) de la plus forte menace des autres membres, + une menace de base.
    // Un monstre ne change de cible qu'au-delà de 110 % (mêlée) / 130 % (distance) : avec 150 %, il ne quitte plus le tank.
    // Avant, seuls les monstres sur un AUTRE membre étaient repris : ceux déjà sur le tank repartaient sur le joueur dès
    // que ses dégâts dépassaient les 110 %, puis revenaient une demi-seconde plus tard (va-et-vient).
    void TauntAll(std::vector<Unit*> const& party)
    {
        int32 menace = sConfigMgr->GetIntDefault("Azimov.Sujets.Menace", 150);
        if (InAzimovDungeon(me))
            menace = sConfigMgr->GetIntDefault("Azimov.Sujets.DonjonsAzimov.Menace", menace);
        float const pct = std::max(110, menace) / 100.0f;
        float const base = float(me->getLevel()) * 100.0f;

        std::vector<Unit*> enemies;
        for (Unit* member : party)
            for (Unit* attacker : member->getAttackers())
                if (CanFight(attacker) && attacker->CanHaveThreatList()
                    && std::find(enemies.begin(), enemies.end(), attacker) == enemies.end())
                    enemies.push_back(attacker);

        uint32 farFromMe = 0;   // monstres proches qui frappent un autre membre (pour le Cri de défi)
        Unit* tauntTarget = nullptr;
        for (Unit* enemy : enemies)
        {
            ThreatManager& mgr = enemy->GetThreatManager();
            if (!mgr.IsThreatenedBy(me))
                mgr.AddThreat(me, 0.0f, nullptr, true, true);

            float highestOther = 0.0f;
            for (ThreatReference const* ref : mgr.GetUnsortedThreatList())
                if (ref->GetVictim() != me)
                    highestOther = std::max(highestOther, ref->GetThreat());

            float wanted = highestOther * pct + base;
            float mine = mgr.GetThreat(me);
            if (mine < wanted)
                mgr.AddThreat(me, wanted - mine, nullptr, true, true);

            if (enemy->GetVictim() != me)
            {
                if (me->IsWithinDistInMap(enemy, 10.0f))
                    ++farFromMe;
                if (!tauntTarget && me->IsWithinDistInMap(enemy, 30.0f) && me->IsWithinLOSInMap(enemy))
                    tauntTarget = enemy;
            }
        }

        // Sorts d'aggro (visibles en jeu) : Cri de défi sur un groupe, sinon Provocation sur un monstre isolé
        _tauntCd = _tauntCd > 500 ? _tauntCd - 500 : 0;
        _shoutCd = _shoutCd > 500 ? _shoutCd - 500 : 0;
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        if (farFromMe >= 2 && !_shoutCd)
        {
            me->CastSpell(me, SPELL_CHALLENGING_SHOUT, true);
            _shoutCd = 30000;
        }
        else if (tauntTarget && !_tauntCd)
        {
            me->CastSpell(tauntTarget, SPELL_TAUNT, true);
            _tauntCd = 8000;
        }
    }

    // Bouclier sur le membre le plus frappé (le tank de préférence), toutes les 10 s au plus
    bool ShieldSomeone(std::vector<Unit*> const& party)
    {
        if (getMSTimeDiff(_lastShield, getMSTime()) < 10000)
            return false;
        Unit* target = nullptr;
        size_t best = 0;
        for (Unit* member : party)
        {
            if (!member->IsAlive() || !me->IsWithinDistInMap(member, 40.0f) || member->HasAura(SPELL_WEAKENED_SOUL)
                || member->HasAura(SPELL_PW_SHIELD))
                continue;
            size_t attackers = member->getAttackers().size();
            if (member->GetEntry() == NPC_SUJET_TANK && attackers)
                attackers += 100;   // le tank passe avant
            if (attackers > best)
            {
                best = attackers;
                target = member;
            }
        }
        if (!target)
            return false;
        CastHealerSpell(target, SPELL_PW_SHIELD, ScaledAmount(me, 5.0f, "Azimov.Sujets.Soins"));
        _lastShield = getMSTime();
        return true;
    }

    // Rénovation sur le membre blessé le plus bas qui ne l'a pas déjà (au plus une toutes les 1,5 s)
    bool RenewSomeone(std::vector<Unit*> const& party, float threshold)
    {
        if (getMSTimeDiff(_lastRenew, getMSTime()) < 1500)
            return false;
        Unit* target = nullptr;
        for (Unit* member : party)
            if (member->IsAlive() && member->GetHealthPct() < threshold && me->IsWithinDistInMap(member, 40.0f)
                && !member->HasAura(SPELL_RENEW, me->GetGUID())
                && (!target || member->GetHealthPct() < target->GetHealthPct()))
                target = member;
        if (!target)
            return false;
        CastHealerSpell(target, SPELL_RENEW, ScaledAmount(me, 1.0f, "Azimov.Sujets.Soins"));
        _lastRenew = getMSTime();
        return true;
    }

    // Sorts de la soigneuse : coût en mana réduit à Azimov.Sujets.Soigneur.CoutMana % (70 par défaut = -30 %).
    // Le sort est lancé sans coût et on retire nous-mêmes le mana réduit (rien n'est lancé s'il en manque).
    SpellCastResult CastHealerSpell(Unit* target, uint32 spellId, int32 bp)
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
        if (!info)
            return SPELL_FAILED_ERROR;
        int32 pct = std::max(0, sConfigMgr->GetIntDefault("Azimov.Sujets.Soigneur.CoutMana", 70));
        int32 cost = std::max(0, info->CalcPowerCost(me, info->GetSchoolMask())) * pct / 100;
        if (me->GetPower(POWER_MANA) < cost)
            return SPELL_FAILED_NO_POWER;
        SpellCastResult res = me->CastSpell(target, spellId,
            CastSpellExtraArgs(TriggerCastFlags(TRIGGERED_IGNORE_POWER_COST | TRIGGERED_IGNORE_REAGENT_COST)).AddSpellBP0(bp));
        if (res == SPELL_CAST_OK && cost > 0)
            me->ModifyPower(POWER_MANA, -cost);
        return res;
    }

    bool HealSomeone(std::vector<Unit*> const& party, float threshold)
    {
        Unit* target = nullptr;
        for (Unit* member : party)
            if (member->IsAlive() && member->GetHealthPct() < threshold && me->IsWithinDistInMap(member, 40.0f)
                && (!target || member->GetHealthPct() < target->GetHealthPct()))
                target = member;
        if (!target)
            return false;
        CastHealerSpell(target, SPELL_HEAL, ScaledAmount(me, 4.0f, "Azimov.Sujets.Soins"));
        return true;
    }

    // Coup fatal porté par un sujet : le cœur n'appelle OnCreatureKill que si le tueur est un joueur.
    // On le fait pour le joueur (Puissance Azimov, butin universel… comme s'il l'avait tué lui-même).
    void KilledUnit(Unit* victim) override
    {
        Creature* killed = victim ? victim->ToCreature() : nullptr;
        Player* owner = Owner();
        if (!killed || !owner || !owner->IsInMap(me))
            return;
        if (Player* recipient = killed->GetLootRecipient())
            if (recipient != owner)
                return;   // monstre attribué à quelqu'un d'autre
        sScriptMgr->OnCreatureKill(owner, killed);
    }

    void JustDied(Unit* /*killer*/) override
    {
        if (Player* owner = Owner())
            Send(owner, "H:" + std::to_string(me->GetEntry()) + "~0~0~" + me->GetName());
        me->DespawnOrUnsummon(5000);
    }

    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        // Pas de retour au point d'apparition : on retourne près du joueur
        me->CombatStop(true);
        if (Player* owner = Owner())
            FollowOwner(owner);
    }

    void MoveInLineOfSight(Unit* /*who*/) override { }   // pas d'aggro spontanée

    // Fin d'un charme : pas d'attaque automatique du dernier « charmeur » (comportement par défaut de CreatureAI)
    void OnCharmed(bool /*isNew*/) override
    {
        if (!me->IsCharmed())
        {
            me->LastCharmerGUID.Clear();
            me->CombatStop(true);
        }
    }

    void UpdateAI(uint32 diff) override
    {
        Player* owner = Owner();
        if (!owner || !InGroup(owner))
        {
            me->DespawnOrUnsummon();   // plus de joueur, ou sujet en trop (plus dans la liste du groupe)
            return;
        }

        // État pour les cadres de groupe de l'addon (vie, mana)
        if (_statusTimer <= diff)
        {
            _statusTimer = 1000;
            uint32 manaPct = me->GetMaxPower(POWER_MANA) > 0 ? uint32(100.0f * me->GetPower(POWER_MANA) / me->GetMaxPower(POWER_MANA)) : 0;
            Send(owner, "H:" + std::to_string(me->GetEntry()) + "~" + std::to_string(uint32(me->GetHealthPct())) + "~"
                + std::to_string(manaPct) + "~" + me->GetName());
        }
        else
            _statusTimer -= diff;

        if (_thinkTimer > diff)
        {
            _thinkTimer -= diff;
            if (me->GetVictim() && !IsCaster() && !IsHealer())
                DoMeleeAttackIfReady();
            return;
        }
        _thinkTimer = 500;

        // Charmé malgré tout (aura posée avant ce correctif) : on rend le sujet au joueur
        if (me->IsCharmed())
            me->RemoveCharmAuras();
        // Après un charme, le cœur remet la faction du gabarit : on reprend celle du joueur
        if (!me->IsCharmed() && me->GetFaction() != SujetFaction(owner))
            me->SetFaction(SujetFaction(owner));
        if (me->IsImmuneToPC())
            me->SetImmuneToPC(false);

        if (owner->IsAlive() && RejoinIfStuck(owner))
            return;

        // Le joueur a pris un niveau : hors combat, le sujet passe à son niveau sur place, vie au même pourcentage
        // (ne plus le faire disparaître : si les 4 disparaissaient ensemble, plus personne ne les rappelait)
        if (me->getLevel() != owner->getLevel() && !me->IsInCombat() && !owner->IsInCombat())
        {
            float pct = me->GetHealthPct();
            ApplySujetLevel(me, owner->getLevel());
            me->SetHealth(std::max<uint32>(1, uint32(me->GetMaxHealth() * pct / 100.0f)));
            me->SetPower(POWER_MANA, me->GetMaxPower(POWER_MANA));
        }

        std::vector<Unit*> party = Party(owner);
        Unit* enemy = PickEnemy(owner, party);

        // Joueur mort : tant que des monstres frappent le groupe, les sujets continuent le combat (plus bas) ;
        // une fois le combat fini, ils se regroupent près du corps et la soigneuse relève le joueur
        if (!owner->IsAlive() && !enemy)
        {
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;   // résurrection en cours : on ne bouge pas
            FollowOwner(owner);
            // Le groupe a péri mais la soigneuse est debout : elle relève le joueur une fois le combat fini
            if (IsHealer() && !me->IsInCombat() && !me->HasUnitState(UNIT_STATE_CASTING) && !owner->IsResurrectRequested()
                && me->IsWithinDistInMap(owner, 30.0f) && me->IsWithinLOSInMap(owner))
            {
                me->GetMotionMaster()->Clear();
                me->StopMoving();
                me->SetFacingToObject(owner);
                me->CastSpell(owner, SPELL_REZ, CastSpellExtraArgs(TriggerCastFlags(TRIGGERED_IGNORE_POWER_COST | TRIGGERED_IGNORE_REAGENT_COST)));
            }
            return;
        }

        RegenMana(owner, enemy != nullptr);

        // Tank : Fureur vertueuse en permanence (remise si elle a été dissipée ou perdue à la mort)
        if (IsTank() && !me->HasAura(SPELL_RIGHTEOUS_FURY))
            me->CastSpell(me, SPELL_RIGHTEOUS_FURY, true);

        if (!enemy)
        {
            if (!_drinking)
                FollowOwner(owner);
            if (IsHealer() && !me->HasUnitState(UNIT_STATE_CASTING))
                if (!HealSomeone(party, 70.0f))
                    RenewSomeone(party, 95.0f);

            // Hors combat : les sujets morts reviennent
            if (_summonTimer <= 500)
            {
                _summonTimer = 5000;
                if (!owner->IsInCombat())
                    EnsureFollowers(owner);
            }
            else
                _summonTimer -= 500;
            return;
        }

        if (IsTank())
            TauntAll(party);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        if (IsHealer())
        {
            ClaimForOwner(enemy);
            // Priorités : soin rapide d'urgence, bouclier sur le plus frappé, Rénovation, soin rapide, puis Châtiment
            if (!HealSomeone(party, 50.0f) && !ShieldSomeone(party) && !RenewSomeone(party, 95.0f)
                && !HealSomeone(party, 80.0f) && me->IsWithinDistInMap(enemy, 30.0f))
                CastHealerSpell(enemy, SPELL_SMITE, ScaledAmount(me, 1.0f, "Azimov.Sujets.Degats"));
            FollowOwner(owner);
            return;
        }

        Engage(enemy);

        if (IsCaster() && me->IsWithinDistInMap(enemy, 30.0f))
        {
            uint32 spell = me->GetEntry() == NPC_SUJET_CASTER ? SPELL_FIREBALL : SPELL_LIGHTNING;
            me->CastSpell(enemy, spell, CastSpellExtraArgs().AddSpellBP0(ScaledAmount(me, 2.5f, "Azimov.Sujets.Degats")));
        }
        else if (!IsCaster())
        {
            UseMeleeAbilities(enemy);
            DoMeleeAttackIfReady();
        }
    }

    // Techniques de mêlée (sinon que des coups blancs) : tank = Coup de tonnerre / 8 s + Heurt de bouclier / 6 s,
    // Kael = Frappe héroïque / 4 s. Dégâts imposés comme pour les sorts (Azimov.Sujets.Degats).
    void UseMeleeAbilities(Unit* enemy)
    {
        _ability1 = _ability1 > 500 ? _ability1 - 500 : 0;
        _ability2 = _ability2 > 500 ? _ability2 - 500 : 0;
        if (!me->IsWithinMeleeRange(enemy))
            return;

        if (IsTank())
        {
            if (!_ability1)
            {
                me->CastSpell(me, SPELL_THUNDER_CLAP, CastSpellExtraArgs(true).AddSpellBP0(ScaledAmount(me, 0.8f, "Azimov.Sujets.Degats")));
                _ability1 = 8000;
            }
            else if (!_ability2)
            {
                me->CastSpell(enemy, SPELL_SHIELD_SLAM, CastSpellExtraArgs(true).AddSpellMod(SPELLVALUE_BASE_POINT1, ScaledAmount(me, 1.5f, "Azimov.Sujets.Degats")));
                _ability2 = 6000;
            }
        }
        else if (me->GetEntry() == NPC_SUJET_MELEE)
        {
            // Kael (voleur) : Attaque pernicieuse toutes les 3 s, Éviscération toutes les 10 s
            if (!_ability2)
            {
                me->CastSpell(enemy, SPELL_EVISCERATE_NPC, CastSpellExtraArgs(true).AddSpellBP0(ScaledAmount(me, 3.5f, "Azimov.Sujets.Degats")));
                _ability2 = 10000;
            }
            else if (!_ability1)
            {
                me->CastSpell(enemy, SPELL_SINISTER_NPC, CastSpellExtraArgs(true).AddSpellBP0(ScaledAmount(me, 1.4f, "Azimov.Sujets.Degats")));
                _ability1 = 3000;
            }
        }
    }

private:
    uint32 _thinkTimer;
    uint32 _summonTimer;
    uint32 _ability1 = 0;  // délai des techniques de mêlée (ms)
    uint32 _ability2 = 3000;
    uint32 _rescueCooldown = 0;  // après un sauvetage, 6 s sans nouvelle détection « sous le sol »
    uint32 _fallTime = 0;  // depuis combien de temps (ms) le sujet est en chute
    uint32 _farTime = 0;   // depuis combien de temps (ms) le sujet est trop loin du joueur
    bool _drinking;
    uint32 _statusTimer;
    uint32 _lastShield = 0;
    uint32 _lastRenew = 0;
    uint32 _tauntCd = 0;   // Provocation (ms)
    uint32 _shoutCd = 0;   // Cri de défi (ms)
};

class azimov_sujets_player : public PlayerScript
{
public:
    azimov_sujets_player() : PlayerScript("azimov_sujets_player") { }

    void OnChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (lang != LANG_ADDON || receiver != player || msg.compare(0, 6, "AZSUJ_") != 0)
            return;

        if (msg == "AZSUJ_Q")
            SendList(player);
        else if (msg.compare(0, 8, "AZSUJ_E:") == 0)
        {
            char* end = nullptr;
            uint32 dungeon = uint32(strtoul(msg.c_str() + 8, &end, 10));
            uint8 role = (end && *end == ':') ? uint8(strtoul(end + 1, nullptr, 10)) : uint8(ROLE_DPS);
            Enter(player, dungeon, role);
        }
    }

    void OnMapChanged(Player* player) override
    {
        bool summon = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto itr = s_groups.find(player->GetGUID().GetCounter());
            if (itr == s_groups.end())
                return;
            if (itr->second.map == player->GetMapId())
            {
                itr->second.pending = false;
                summon = true;
            }
            else if (!itr->second.pending && player->IsAlive() && !player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
                s_groups.erase(itr);   // sorti du donjon vivant : fin du groupe de sujets
            // Mort et esprit libéré (cimetière hors du donjon) : le groupe est gardé,
            // les sujets reviennent dès que le joueur rentre dans le donjon.
        }
        if (summon)
            EnsureFollowers(player);
    }

    // Fin de téléportation proche (même carte) : les sujets restés à l'ancien endroit rejoignent le joueur
    void OnUpdateZone(Player* player, uint32 /*newZone*/, uint32 /*newArea*/) override
    {
        RecallFollowers(player);
    }

    // Soins / buffs du joueur sur un sujet : le client 4.3.4 refuse d'« aider » un PNJ qui n'est pas dans son
    // groupe et lance le sort sur le joueur lui-même. Si le joueur a un de ses sujets en cible et que le sort
    // bénéfique allait sur lui, on le redirige sur le sujet (portée et ligne de vue vérifiées).
    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        SpellInfo const* info = spell->GetSpellInfo();
        if (!info || !info->IsPositive() || spell->m_targets.GetUnitTarget() != player)
            return;
        if (!(info->GetExplicitTargetMask() & (TARGET_FLAG_UNIT_ALLY | TARGET_FLAG_UNIT | TARGET_FLAG_UNIT_RAID | TARGET_FLAG_UNIT_PARTY)))
            return;

        ObjectGuid selection = player->GetTarget();
        if (selection.IsEmpty() || selection == player->GetGUID() || !selection.IsCreature())
            return;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto itr = s_groups.find(player->GetGUID().GetCounter());
            if (itr == s_groups.end())
                return;
            if (std::find(itr->second.guids.begin(), itr->second.guids.end(), selection) == itr->second.guids.end())
                return;
        }
        Creature* sujet = ObjectAccessor::GetCreature(*player, selection);
        if (!sujet || !sujet->IsAlive())
            return;
        float range = info->GetMaxRange(true, player, spell);
        if (!player->IsWithinDistInMap(sujet, std::max(range, 5.0f)) || !player->IsWithinLOSInMap(sujet))
            return;
        spell->m_targets.SetUnitTarget(sujet);
    }

    void OnLogout(Player* player) override
    {
        std::lock_guard<std::mutex> guard(s_lock);
        s_groups.erase(player->GetGUID().GetCounter());
    }
};

// Dégâts infligés / subis par rôle (Azimov.Sujets.<Role>.Degats / .DegatsSubis)
// + réglages des donjons Azimov (Azimov.Sujets.DonjonsAzimov.*)
class azimov_sujets_damage : public UnitScript
{
public:
    azimov_sujets_damage() : UnitScript("azimov_sujets_damage") { }

    static float Factor(Unit* target, Unit* attacker)
    {
        return RolePct(attacker, "Degats") * RolePct(target, "DegatsSubis")
             * DonjonPct(attacker, "Degats") * DonjonPct(target, "DegatsSubis");
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        if (float f = Factor(target, attacker); f != 1.0f)
            damage = uint32(float(damage) * f);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage) override
    {
        if (damage > 0)
            if (float f = Factor(target, attacker); f != 1.0f)
                damage = int32(float(damage) * f);
    }

    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage) override
    {
        if (float f = Factor(target, attacker); f != 1.0f)
            damage = uint32(float(damage) * f);
    }
};

void AddSC_azimov_sujets()
{
    new azimov_sujets_damage();
    RegisterCreatureAI(npc_azimov_sujet);
    new azimov_sujets_player();
}
