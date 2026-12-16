/*
 * Azimov - Désenchantement des légendaires et du butin du monde.
 * Objets concernés :
 *   - les objets de la table azimov_world_loot ;
 *   - les objets custom (ID >= 1 000 000) légendaires (qualité 5) ou de qualité 8, armes et armures ;
 *   - les variantes de la Forge (table azimov_forge) de ces objets.
 * Le désenchantement ne donne pas de butin : l'objet est détruit et le joueur reçoit de la
 * Puissance Azimov (Min à Max, ou Beni pour une variante « Béni par Azimov »).
 * worldserver.conf :
 *   Azimov.Desenchantement.Enable     = 1
 *   Azimov.Desenchantement.Min        = 10
 *   Azimov.Desenchantement.Max        = 25
 *   Azimov.Desenchantement.Beni       = 50
 *   Azimov.Desenchantement.Competence = 1   (enchantement minimum requis)
 *   Azimov.Desenchantement.Qualite8.Enable = 1   (qualité 8 désenchantable)
 *   Azimov.Desenchantement.Qualite8.Min    = 25
 *   Azimov.Desenchantement.Qualite8.Max    = 50
 *   Azimov.Desenchantement.Qualite8.Beni   = 100
 * Monnaie : Azimov.Puissance.MonnaieId (900). Tables lues au premier désenchantement.
 */

#ifndef AZIMOV_DISENCHANT_H
#define AZIMOV_DISENCHANT_H

#include "Define.h"

class Item;
class Player;

namespace AzimovDisenchant
{
    // Vrai si l'objet se désenchante en Puissance Azimov.
    TC_GAME_API bool IsEligible(uint32 itemId);
    // Détruit l'objet et donne la Puissance Azimov ; renvoie la quantité donnée (0 = rien fait).
    TC_GAME_API uint32 Disenchant(Player* player, Item* item);
}

#endif
