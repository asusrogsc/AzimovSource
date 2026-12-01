/*
 * Azimov - Forge (inspirée de « Forgé par les Titans »).
 * Chaque objet concerné possède 4 variantes pré-générées (Item-sparse client + azhotfixes serveur) :
 *   1 = De guerre (+5), 2 = Forgé par les Titans (+15), 3 = Forgé par les Titans (+20), 4 = Béni par Azimov (+30).
 * Le tirage a lieu à la création du butin (LootItem), à l'achat chez un PNJ et à la fabrication
 * (objets à l'unité) : l'objet est remplacé par sa variante.
 * Table azworld2.azimov_forge (item, tier, variant), chargée au premier butin.
 */

#ifndef AZIMOV_FORGE_H
#define AZIMOV_FORGE_H

#include "Define.h"

class Item;
class Player;

namespace AzimovForge
{
    // Renvoie l'objet à mettre dans le butin : l'objet lui-même, ou une de ses variantes si le tirage réussit.
    TC_GAME_API uint32 Roll(uint32 itemId);
    // Vrai si l'objet a des variantes (objet de base concerné par la Forge).
    TC_GAME_API bool HasVariants(uint32 itemId);
    // Message au joueur (et annonce serveur pour « Béni par Azimov ») si l'objet est une variante.
    TC_GAME_API void Announce(Player* player, Item* item);
    // 0 si l'objet n'est pas une variante, sinon le palier (1 à 4).
    TC_GAME_API uint8 GetTier(uint32 itemId);
    // Message au joueur (et annonce serveur pour « Béni par Azimov ») quand il reçoit une variante par le butin.
    TC_GAME_API void OnItemReceived(Player* player, Item* item, bool received, bool created);
}

#endif
