/*
 * Azimov - Rayons de butin : voir AzimovLootBeam.h.
 * worldserver.conf :
 *   Azimov.LootBeam.Enable = 1
 *   Azimov.LootBeam.MinQuality = 2   (2 = vert, 3 = bleu, 4 = violet…)
 */

#include "AzimovLootBeam.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "ItemTemplate.h"
#include "Loot.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include <mutex>
#include <unordered_map>

namespace
{
    std::unordered_map<ObjectGuid, ObjectGuid> sBeams; // cadavre -> rayon
    std::mutex sBeamsLock;

    uint32 BeamEntry(uint32 quality)
    {
        switch (quality)
        {
            case 2: return 1000040; // vert
            case 3: return 1000041; // bleu
            case 4: return 1000042; // violet
            case 5:
            case 6: return 1000043; // doré (légendaire, artefact)
            case 8: return 1000044; // rouge
            case 9: return 1000045; // argent
            default: return 0;
        }
    }

    // Classement des qualités pour garder la meilleure (8 et 9 sont au-dessus du légendaire, 7 = héritage ignoré)
    uint32 Rank(uint32 quality)
    {
        switch (quality)
        {
            case 9: return 100;
            case 8: return 90;
            case 7: return 0;
            default: return quality;
        }
    }
}

void AzimovLootBeam::OnLootGenerated(Creature* creature)
{
    if (!creature || !sConfigMgr->GetBoolDefault("Azimov.LootBeam.Enable", true))
        return;

    uint32 const minQuality = uint32(sConfigMgr->GetIntDefault("Azimov.LootBeam.MinQuality", 2));
    uint32 best = 0;
    for (LootItem const& item : creature->loot.items)
    {
        if (item.is_currency || item.needs_quest)
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item.itemid);
        if (!proto || proto->GetQuality() < minQuality || proto->GetQuality() == 7)
            continue;
        if (Rank(proto->GetQuality()) > Rank(best))
            best = proto->GetQuality();
    }

    uint32 entry = best ? BeamEntry(best) : 0;
    if (!entry)
        return;

    Remove(creature); // ancien rayon éventuel

    // disparaît au plus tard avec le cadavre
    uint32 duration = std::max<uint32>(creature->GetCorpseDelay(), 60);
    if (GameObject* go = creature->SummonGameObject(entry, creature->GetPosition(), QuaternionData::fromEulerAnglesZYX(creature->GetOrientation(), 0.f, 0.f), duration))
    {
        std::lock_guard<std::mutex> lock(sBeamsLock);
        sBeams[creature->GetGUID()] = go->GetGUID();
    }
}

void AzimovLootBeam::Remove(Creature* creature)
{
    if (!creature)
        return;

    ObjectGuid goGuid;
    {
        std::lock_guard<std::mutex> lock(sBeamsLock);
        auto itr = sBeams.find(creature->GetGUID());
        if (itr == sBeams.end())
            return;
        goGuid = itr->second;
        sBeams.erase(itr);
    }

    if (GameObject* go = ObjectAccessor::GetGameObject(*creature, goGuid))
        go->Delete();
}
