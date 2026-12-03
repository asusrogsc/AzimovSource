/* Copyright (C) 2026 AzimovSource contributors. GPL v2 or later; see COPYING. */
#ifndef AZIMOV_ALYSRAZOR_SPELLS_H
#define AZIMOV_ALYSRAZOR_SPELLS_H
#include "alysrazor_combat.h"
#include "SpellScript.h"

namespace Firelands::AlysrazorCombat
{
class spell_alys_combat_firestorm : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_SCHOOL_DAMAGE;
    }
    bool Exposed(WorldObject* object)
    {
        Creature* caster = GetCaster() ? GetCaster()->ToCreature() : nullptr;
        boss_alysrazor_combat* boss = caster && caster->GetEntry() == Boss ? BossAIFor(caster) : nullptr;
        Player* p = object ? object->ToPlayer() : nullptr;
        return boss && boss->running && boss->phase == Phase::Storm && Eligible(caster,p) && !boss->IsSheltered(p);
    }
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([this](WorldObject* target) { return !Exposed(target); });
    }
    void Damage()
    {
        if (!Exposed(GetHitUnit())) SetHitDamage(0);
    }
    void Register() override
    {
        OnHit.Register(&spell_alys_combat_firestorm::Damage);
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(m_scriptSpellId))
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                if (info->Effects[i].Effect == SPELL_EFFECT_SCHOOL_DAMAGE)
                    for (SpellImplicitTargetInfo const& target : {info->Effects[i].TargetA,info->Effects[i].TargetB})
                        if (target.IsArea() && target.GetObjectType() == TARGET_OBJECT_TYPE_UNIT)
                            OnObjectAreaTargetSelect.Register(&spell_alys_combat_firestorm::Filter,SpellEffIndex(i),target.GetTarget());
    }
};

class spell_alys_combat_molting : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL;
    }
    void Tick(AuraEffect const* effect)
    {
        PreventDefaultAction();
        Creature* target = GetTarget() ? GetTarget()->ToCreature() : nullptr;
        boss_alysrazor_combat* boss = target && target->GetEntry() == Boss ? BossAIFor(target) : nullptr;
        if (boss && boss->running && boss->phase == Phase::Air && boss->sweeping)
        {
            unsigned const ticks = effect->GetPeriod() > 0 && GetMaxDuration() > 0
                ? std::max(1u,unsigned(GetMaxDuration()/effect->GetPeriod())) : 9u;
            boss->DropFeathers(M::FeathersAtTick(M::FeatherCount(target->GetMap()->Is25ManRaid()),effect->GetTickNumber(),ticks),true);
        }
    }
    void Register() override
    {
        OnEffectPeriodic.Register(&spell_alys_combat_molting::Tick,EFFECT_0,SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};

class spell_alys_combat_power : public SpellScript
{
    bool accepted = false;
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_APPLY_AURA && ValidateSpellInfo({Wings,Razor});
    }
    void Before()
    {
        accepted = false;
        Creature* ring = GetCaster() ? GetCaster()->ToCreature() : nullptr;
        Player* p = GetHitUnit() ? GetHitUnit()->ToPlayer() : nullptr;
        if (ring && ring->GetEntry() == PowerRing && ring->AI() && ring->AI()->GetData(RoleQuery) == AddRole)
        {
            auto* ai = static_cast<npc_alysrazor_combat_add*>(ring->AI());
            boss_alysrazor_combat* boss = ai->Owner();
            if (boss && boss->running && Eligible(ring,p) && ring->GetExactDist2d(p) <= 4.5f && std::abs(ring->GetPositionZ()-p->GetPositionZ()) <= 4.5f
                && ((boss->phase == Phase::Air && p->HasAura(Wings)) || boss->phase == Phase::Tornadoes))
                accepted = ai->ringPlayers.insert(p->GetGUID()).second;
        }
        if (!accepted)
        {
            PreventHitAura();
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i) PreventHitDefaultEffect(SpellEffIndex(i));
        }
    }
    void After()
    {
        Player* p = GetHitUnit() ? GetHitUnit()->ToPlayer() : nullptr;
        if (!accepted || !p) return;
        boss_alysrazor_combat* boss = BossAIFor(p);
        if (Aura* wings = p->GetAura(Wings); wings && boss && boss->phase == Phase::Air)
        {
            wings->SetMaxDuration(30000);
            wings->SetDuration(30000);
        }
        if (p->GetAuraCount(PowerBuff) >= 25) p->CastSpell(p,Razor,true);
    }
    void Register() override
    {
        BeforeHit.Register(&spell_alys_combat_power::Before);
        AfterHit.Register(&spell_alys_combat_power::After);
    }
};

class spell_alys_combat_wound : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE;
    }
    void Tick(AuraEffect const*)
    {
        if (GetTarget()->HealthBelowPct(50))
        {
            PreventDefaultAction();
            Remove();
        }
    }
    void Register() override
    {
        OnEffectPeriodic.Register(&spell_alys_combat_wound::Tick,EFFECT_0,SPELL_AURA_PERIODIC_DAMAGE);
    }
};

class spell_alys_combat_brushfire : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_TRIGGER_SPELL;
    }
    void Suppress(SpellEffIndex effect)
    {
        // Successful casts spawn exactly one owned projectile through the AI.
        PreventHitDefaultEffect(effect);
    }
    void Register() override
    {
        OnEffectLaunch.Register(&spell_alys_combat_brushfire::Suppress,EFFECT_0,SPELL_EFFECT_TRIGGER_SPELL);
        OnEffectLaunchTarget.Register(&spell_alys_combat_brushfire::Suppress,EFFECT_0,SPELL_EFFECT_TRIGGER_SPELL);
    }
};
class spell_alys_combat_cataclysm : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_SEND_EVENT;
    }
    void Suppress(SpellEffIndex effect) { PreventHitDefaultEffect(effect); }
    void Register() override
    {
        // Never run an unrelated DB event 29096/28784 as well as the owned meteor.
        OnEffectHit.Register(&spell_alys_combat_cataclysm::Suppress,EFFECT_0,SPELL_EFFECT_SEND_EVENT);
        OnEffectHitTarget.Register(&spell_alys_combat_cataclysm::Suppress,EFFECT_0,SPELL_EFFECT_SEND_EVENT);
    }
};
class spell_alys_combat_feather_cleanup : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_1].ApplyAuraName == SPELL_AURA_MOD_INCREASE_SPEED;
    }
    void Clear(AuraEffect const*, AuraEffectHandleModes)
    {
        Player* p = GetTarget() ? GetTarget()->ToPlayer() : nullptr;
        if (!p || p->GetMapId() != 720) return;
        for (uint32 id : {98762u,98769u,98768u,98767u,98765u,98771u,98770u,98761u,98764u,98766u,uint32(FeatherBar)})
            p->RemoveAurasDueToSpell(id);
        p->SetPower(POWER_ALTERNATE_POWER,0);
    }
    void Register() override
    {
        AfterEffectRemove.Register(&spell_alys_combat_feather_cleanup::Clear,EFFECT_1,SPELL_AURA_MOD_INCREASE_SPEED,AURA_EFFECT_HANDLE_REAL);
    }
};
class spell_alys_combat_wings_cleanup : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].ApplyAuraName == SPELL_AURA_FLY;
    }
    void Clear(AuraEffect const*, AuraEffectHandleModes)
    {
        Player* p = GetTarget() ? GetTarget()->ToPlayer() : nullptr;
        if (p && p->GetMapId() == 720) p->RemoveAurasDueToSpell(FeatherBuff);
    }
    void Register() override
    {
        AfterEffectRemove.Register(&spell_alys_combat_wings_cleanup::Clear,EFFECT_0,SPELL_AURA_FLY,AURA_EFFECT_HANDLE_REAL);
    }
};
class spell_alys_combat_burnout : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_1].ApplyAuraName == SPELL_AURA_PROC_TRIGGER_SPELL && ValidateSpellInfo({99433});
    }
    bool Check(ProcEventInfo& event)
    {
        return event.GetSpellInfo() && event.GetDamageInfo() && event.GetActor()
            && event.GetActor()->IsAlive() && event.GetActor()->GetMaxPower(POWER_MANA) != 0;
    }
    void Restore(AuraEffect const*, ProcEventInfo& event)
    {
        PreventDefaultAction();
        if (Unit* caster = event.GetActor()) caster->CastSpell(caster,99433,true);
    }
    void Register() override
    {
        DoCheckProc.Register(&spell_alys_combat_burnout::Check);
        OnEffectProc.Register(&spell_alys_combat_burnout::Restore,EFFECT_1,SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

class spell_alys_combat_hazard_targets : public SpellScript
{
    bool Relevant(Creature* c) const
    {
        if (!c) return false;
        if (c->GetEntry() == Volcano)
            if (TempSummon* summon = c->ToTempSummon())
                if (Creature* boss = FindBoss(c)) return summon->GetSummonerGUID() == boss->GetGUID();
        return c->AI() && c->AI()->GetData(RoleQuery) == AddRole;
    }
    bool SafeTarget(WorldObject* object)
    {
        Creature* caster = GetCaster() ? GetCaster()->ToCreature() : nullptr;
        if (!Relevant(caster)) return true; // no interference with another script/encounter
        auto* ai = caster->GetEntry() == Volcano ? nullptr : static_cast<npc_alysrazor_combat_add*>(caster->AI());
        boss_alysrazor_combat* boss = ai ? ai->Owner() : BossAIFor(caster);
        Player* p = object ? object->ToPlayer() : nullptr;
        if (!boss || !boss->running || !Eligible(caster,p) || (ai && ai->claimed)) return false;
        float radius = 0.0f;
        switch (caster->GetEntry())
        {
            case Brushfire: radius = 4.0f; break;
            case Cloud: radius = 4.0f; break;
            case Tornado: radius = 4.0f; break;
            case Vortex: radius = 15.0f; break;
            case Meteor: radius = ai->small ? 2.0f : 5.0f; break;
            case Volcano: radius = 6.0f; break;
            case Worm:
                return caster->GetExactDist(p) <= 18.0f && caster->HasInArc(35.0f*M::Pi/180.0f,p)
                    && std::abs(p->GetPositionZ()-caster->GetPositionZ()) <= 5.0f;
            default: return true;
        }
        return caster->GetExactDist(p) <= radius;
    }
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([this](WorldObject* object) { return !SafeTarget(object); });
    }
    void Protect()
    {
        if (SafeTarget(GetHitUnit())) return;
        PreventHitAura();
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i) PreventHitDefaultEffect(SpellEffIndex(i));
    }
    void Register() override
    {
        BeforeHit.Register(&spell_alys_combat_hazard_targets::Protect);
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(m_scriptSpellId))
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                if (info->Effects[i].IsEffect())
                    for (SpellImplicitTargetInfo const& target : {info->Effects[i].TargetA,info->Effects[i].TargetB})
                        if (target.IsArea() && target.GetObjectType() == TARGET_OBJECT_TYPE_UNIT)
                            OnObjectAreaTargetSelect.Register(&spell_alys_combat_hazard_targets::Filter,SpellEffIndex(i),target.GetTarget());
    }
};

inline void RegisterSpellScripts()
{
    RegisterSpellScript(spell_alys_combat_firestorm);
    RegisterSpellScript(spell_alys_combat_burnout);
    RegisterSpellScript(spell_alys_combat_hazard_targets);
    RegisterSpellScript(spell_alys_combat_molting);
    RegisterSpellScript(spell_alys_combat_power);
    RegisterSpellScript(spell_alys_combat_wound);
    RegisterSpellScript(spell_alys_combat_brushfire);
    RegisterSpellScript(spell_alys_combat_cataclysm);
    RegisterSpellScript(spell_alys_combat_feather_cleanup);
    RegisterSpellScript(spell_alys_combat_wings_cleanup);
}
}
#endif
