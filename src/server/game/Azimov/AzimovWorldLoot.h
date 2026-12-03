/*
 * Azimov - Légendaires en butin du monde.
 * À la mort d'un monstre (Unit::Kill, après la génération du butin), chaque légendaire de la table
 * azimov_world_loot a une petite chance de tomber. La version donnée dépend du joueur visé :
 * sa classe (class_mask) et son niveau (tranche min_level la plus haute <= niveau du joueur).
 * L'objet reste figé à ce niveau. La version 85 passe ensuite par la Forge (variantes azimov_forge),
 * puisque le butin est créé par LootItem.
 * Table azworld2.azimov_world_loot (legendary, class_mask, min_level, item, chance, enabled, comment),
 * chargée au premier monstre tué.
 */

#ifndef AZIMOV_WORLD_LOOT_H
#define AZIMOV_WORLD_LOOT_H

#include "Define.h"

class Creature;
class Player;

namespace AzimovWorldLoot
{
    // looter = joueur qui a le droit au butin (tueur, ou joueur désigné par le groupe).
    TC_GAME_API void OnLootGenerated(Creature* creature, Player* looter);
}

#endif
