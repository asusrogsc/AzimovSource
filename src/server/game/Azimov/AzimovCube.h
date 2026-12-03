/*
 * Azimov - Cube d'Azimov (le cube de Kanai de Diablo III, version WoW).
 *
 * Au cube (gameobject), le joueur détruit un objet légendaire pour extraire son pouvoir (le sort « à l'équipement »
 * listé dans world.azimov_cube_powers). Il peut ensuite porter 1 pouvoir par emplacement : Arme, Armure, Bijou.
 * Pouvoirs par personnage (characters.character_azimov_cube / character_azimov_cube_slots).
 * Le cube n'est visible qu'après le haut fait Azimov.Cube.HautFait (0 = toujours visible).
 * Pas de cumul : un pouvoir du cube ne s'applique pas si un objet équipé donne déjà ce sort.
 */

#ifndef AZIMOV_CUBE_H
#define AZIMOV_CUBE_H

#include "Define.h"
#include <string>

class GameObject;
class Item;
class Player;
class WorldObject;

namespace AzimovCube
{
    // Configuration (démarrage et .reload config) et table des pouvoirs.
    TC_GAME_API void LoadConfig();
    TC_GAME_API void LoadPowers();

    // WorldObject::CanSeeOrDetect : vrai si obj est le cube et que seer n'a pas le haut fait requis.
    TC_GAME_API bool IsHiddenFor(WorldObject const* seer, WorldObject const* obj);

    // AchievementMgr<Player>::CompletedAchievement : fait apparaître le cube tout de suite.
    TC_GAME_API void OnAchievementCompleted(Player* player, uint32 achievementId);

    // Player::ApplyEquipSpell : un sort d'équipement vient d'être appliqué ou retiré (évite le cumul).
    TC_GAME_API void OnEquipSpell(Player* player, uint32 spellId, Item* item, bool apply);

    TC_GAME_API void OnLogin(Player* player);
    TC_GAME_API void OnLogout(Player* player);
    TC_GAME_API void OnDelete(uint32 guidLow);
    TC_GAME_API void Refresh(Player* player);

    // Message d'addon du client (texte commençant par « AZCUBE_ »).
    TC_GAME_API void HandleAddon(Player* player, std::string const& msg);

    // Clic sur le cube : ouvre le panneau du client.
    TC_GAME_API void Open(Player* player, GameObject* cube);
}

#endif
