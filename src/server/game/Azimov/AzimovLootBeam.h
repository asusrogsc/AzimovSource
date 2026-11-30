/*
 * Azimov - Rayons de butin (à la Diablo) : un rayon de lumière coloré sur les cadavres qui ont un objet de qualité,
 * jusqu'à ce qu'ils soient fouillés et vidés.
 * Vert (2), bleu (3), violet (4), doré (5 et 6), rouge (8), argent (9). Gameobjects 1000040-1000045.
 */

#ifndef AZIMOV_LOOT_BEAM_H
#define AZIMOV_LOOT_BEAM_H

#include "Define.h"

class Creature;

namespace AzimovLootBeam
{
    // Après la génération du butin d'une créature (Unit::Kill).
    TC_GAME_API void OnLootGenerated(Creature* creature);
    // Butin vidé ou cadavre retiré : supprime le rayon.
    TC_GAME_API void Remove(Creature* creature);
}

#endif
