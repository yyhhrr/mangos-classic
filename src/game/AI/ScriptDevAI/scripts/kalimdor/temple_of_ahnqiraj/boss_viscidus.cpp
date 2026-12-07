/* This file is part of the ScriptDev2 Project. See AUTHORS file for Copyright information
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/* ScriptData
SDName: Boss_Viscidus
SD%Complete: 95
SDComment:
SDCategory: Temple of Ahn'Qiraj
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "temple_of_ahnqiraj.h"
#include "AI/ScriptDevAI/base/CombatAI.h"
#include "Spells/Scripts/SpellScript.h"

enum
{
    // emotes
    EMOTE_SLOW                  = -1531041,
    EMOTE_FREEZE                = -1531042,
    EMOTE_FROZEN                = -1531043,
    EMOTE_CRACK                 = -1531044,
    EMOTE_SHATTER               = -1531045,
    EMOTE_EXPLODE               = -1531046,

    // Timer spells
    SPELL_POISON_SHOCK          = 25993,
    SPELL_POISONBOLT_VOLLEY     = 25991,
    SPELL_TOXIN_CLOUD           = 25989,

    // Debuffs gained by the boss on frost damage
    SPELL_VISCIDUS_SLOWED       = 26034,
    SPELL_VISCIDUS_SLOWED_MORE  = 26036,
    SPELL_VISCIDUS_FREEZE       = 25937,

    // Proc spells handling the various stages based on hits
    SPELL_MEMBRANE_VISCIDUS     = 25994,                    // Damage reduction spell
    SPELL_VISCIDUS_WEAKNESS     = 25926,                    // Aura which procs at damage - triggers the slow spells

    // When frost damage exceeds a certain limit, then boss explodes
    SPELL_VISCIDUS_EXPLODE      = 25938,
    SPELL_VISCIDUS_SUICIDE_TRIGGER = 26003,                 // Cast when Viscidus shatters and is below 10% HP - triggers 26002
    SPELL_VISCIDUS_SUICIDE      = 26002,                    // Actual suicide spell
    SPELL_HATE_TO_ZERO          = 20538,

    // Spell for globs
    SPELL_REJOIN_VISCIDUS       = 25896,
    SPELL_SUMMON_GLOBS          = 25885,                    // summons npc 15667 using spells from 25865 to 25884; All spells have target coords
    SPELL_VISCIDUS_SHRINKS_1    = 25893,
    SPELL_VISCIDUS_SHRINKS_2    = 27934,
    SPELL_DESPAWN_GLOBS         = 26608,
    SPELL_VISCIDUS_GROWS        = 25897,
    SPELL_GLOB_SPEED            = 26633,

    // Spell for Toxic Slime (green poisonous clouds)
    SPELL_SUMMON_TOXIC_SLIME    = 26584,
    SPELL_SUMMON_TOXIC_SLIME_2  = 26577,
    SPELL_DESPAWN_TOXIC_SLIMES  = 26585,

    // Make Viscidus invisible and passive
    SPELL_STUN_SELF             = 25900,
    SPELL_INVIS_SELF            = 25905,
    SPELL_INVIS_STALKER         = 27933,

    NPC_GLOB_OF_VISCIDUS        = 15667,
    NPC_TOXIC_SLIME             = 15925,

    MAX_VISCIDUS_GLOBS          = 20,                       // there are 20 summoned globs; each glob = 5% hp
    POINT_REJOIN                = 1,

    // hitcounts
    HITCOUNT_SLOW               = 100,
    HITCOUNT_SLOW_MORE          = 150,
    HITCOUNT_FREEZE             = 200,
    HITCOUNT_CRACK              = 50,
    HITCOUNT_SHATTER            = 100,
    HITCOUNT_EXPLODE            = 150,

    // phases
    PHASE_NORMAL                = 1,
    PHASE_SLOWED                = 2,
    PHASE_SLOWED_MORE           = 3,
    PHASE_FROZEN                = 4,
    PHASE_EXPLODED              = 5,
    PHASE_REJOIN                = 6,
    PHASE_SUICIDE               = 7,
};

static const uint32 auiGlobSummonSpells[MAX_VISCIDUS_GLOBS] = { 25865, 25866, 25867, 25868, 25869, 25870, 25871, 25872, 25873, 25874, 25875, 25876, 25877, 25878, 25879, 25880, 25881, 25882, 25883, 25884 };

static const Position resetPoint = { -7992.0f, 1041.0f, -23.84f, 0.0 };

static uint32 GetViscidusGlobCount(Unit const& target)
{
    return static_cast<uint32>(std::min<uint64>(MAX_VISCIDUS_GLOBS, uint64(target.GetHealth()) * MAX_VISCIDUS_GLOBS / target.GetMaxHealth()));
}

enum ViscidusActions
{
    VISCIDUS_TOXIN,
    VISCIDUS_POISON_SHOCK,
    VISCIDUS_POISON_BOLT_VOLLEY,
    VISCIDUS_ACTION_MAX,
    VISCIDUS_EXPLODE,
    VISCIDUS_REJOIN,
    VISCIDUS_ACCELERATE_GLOBS,
    VISCIDUS_GLOB_TIMEOUT,
};

struct boss_viscidusAI : public CombatAI
{
    boss_viscidusAI(Creature* creature) : CombatAI(creature, VISCIDUS_ACTION_MAX), m_instance(static_cast<ScriptedInstance*>(creature->GetInstanceData()))
    {
        AddCombatAction(VISCIDUS_TOXIN, 30000u);
        AddCombatAction(VISCIDUS_POISON_SHOCK, 7000, 12000);
        AddCombatAction(VISCIDUS_POISON_BOLT_VOLLEY, 10000, 15000);
        AddCustomAction(VISCIDUS_EXPLODE, true, [&]() { HandleExplode(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(VISCIDUS_REJOIN, true, [&]() { HandleRejoin(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(VISCIDUS_ACCELERATE_GLOBS, true, [&]() { AccelerateGlobs(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(VISCIDUS_GLOB_TIMEOUT, true, [&]() { FinishGlobPhase(); }, TIMER_COMBAT_COMBAT);
        m_creature->GetCombatManager().SetLeashingCheck([&](Unit* /*unit*/, float /*x*/, float /*y*/, float /*z*/) -> bool
        {
            return m_creature->GetDistance(resetPoint.x, resetPoint.y, resetPoint.z, DIST_CALC_COMBAT_REACH) < 10.0f;
        });
    }

    ScriptedInstance* m_instance;

    uint8 m_phase;

    uint32 m_hitCount;

    GuidSet m_activeGlobs;
    GuidSet m_toxicSlimes;
    uint32 m_healthBeforeExplosion = 0;
    uint32 m_expectedGlobs = 0;
    uint32 m_summonedGlobs = 0;
    uint32 m_killedGlobs = 0;
    bool m_waitingForGlobs = false;

    void Reset() override
    {
        CombatAI::Reset();
        m_phase    = PHASE_NORMAL;
        m_hitCount = 0;

        SetDeathPrevention(true);
    }

    void Aggro(Unit* /*who*/) override
    {
        if (m_instance)
            m_instance->SetData(TYPE_VISCIDUS, IN_PROGRESS);

        DoCastSpellIfCan(nullptr, SPELL_MEMBRANE_VISCIDUS, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
        DoCastSpellIfCan(nullptr, SPELL_VISCIDUS_WEAKNESS, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void EnterEvadeMode() override
    {
        if (m_instance)
            m_instance->SetData(TYPE_VISCIDUS, FAIL);

        CleanupSummons();
        CombatAI::EnterEvadeMode();
    }

    void JustDied(Unit* /*killer*/) override
    {
        CleanupSummons();
        if (m_instance)
            m_instance->SetData(TYPE_VISCIDUS, DONE);
    }

    void DespawnGlobs()
    {
        GuidSet activeGlobs;
        activeGlobs.swap(m_activeGlobs);
        for (ObjectGuid guid : activeGlobs)
            if (Creature* glob = m_creature->GetMap()->GetCreature(guid))
                glob->ForcedDespawn();
    }

    void CleanupSummons()
    {
        DisableTimer(VISCIDUS_EXPLODE);
        DisableTimer(VISCIDUS_REJOIN);
        DisableTimer(VISCIDUS_ACCELERATE_GLOBS);
        DisableTimer(VISCIDUS_GLOB_TIMEOUT);
        DespawnGlobs();
        for (ObjectGuid guid : m_toxicSlimes)
        {
            if (Creature* slime = m_creature->GetMap()->GetCreature(guid))
            {
                slime->RemoveDynObject(SPELL_TOXIN_CLOUD);
                slime->ForcedDespawn();
            }
        }
        m_toxicSlimes.clear();
        DoCastSpellIfCan(m_creature, SPELL_DESPAWN_GLOBS, CAST_TRIGGERED);
        DoCastSpellIfCan(m_creature, SPELL_DESPAWN_TOXIC_SLIMES, CAST_TRIGGERED);
    }

    void JustSummoned(Creature* summoned) override
    {
        if (summoned->GetEntry() == NPC_TOXIC_SLIME)
            m_toxicSlimes.insert(summoned->GetObjectGuid());
        else if (summoned->GetEntry() == NPC_GLOB_OF_VISCIDUS && m_phase == PHASE_EXPLODED && m_summonedGlobs < m_expectedGlobs &&
                 m_activeGlobs.insert(summoned->GetObjectGuid()).second)
        {
            ++m_summonedGlobs;
            uint32 const shrink = m_summonedGlobs * (m_creature->GetMaxHealth() / MAX_VISCIDUS_GLOBS);
            m_creature->SetHealth(std::max(1u, m_healthBeforeExplosion - shrink));
            DoCastSpellIfCan(m_creature, SPELL_VISCIDUS_SHRINKS_2, CAST_TRIGGERED);
            summoned->AI()->SetReactState(REACT_PASSIVE);
            float x, y, z;
            m_creature->GetRespawnCoord(x, y, z);
            summoned->GetMotionMaster()->MovePoint(POINT_REJOIN, x, y, z, FORCED_MOVEMENT_RUN);
        }
    }

    void SummonedCreatureJustDied(Creature* summoned) override
    {
        if (m_phase == PHASE_EXPLODED && m_activeGlobs.erase(summoned->GetObjectGuid()))
        {
            ++m_killedGlobs;
            CheckGlobsFinished();
        }
    }

    void SummonedCreatureDespawn(Creature* summoned) override
    {
        if (m_phase == PHASE_EXPLODED && m_activeGlobs.erase(summoned->GetObjectGuid()))
            CheckGlobsFinished();
    }

    void SummonedMovementInform(Creature* summoned, uint32 motionType, uint32 pointId) override
    {
        if (m_phase != PHASE_EXPLODED || motionType != POINT_MOTION_TYPE || pointId != POINT_REJOIN || !summoned->IsAlive())
            return;

        if (!m_activeGlobs.erase(summoned->GetObjectGuid()))
            return;

        summoned->CastSpell(m_creature, SPELL_REJOIN_VISCIDUS, TRIGGERED_OLD_TRIGGERED);
        summoned->ForcedDespawn();

        CheckGlobsFinished();
    }

    void SetPhase(uint8 phase)
    {
        m_phase = phase;
        // Removing Freeze calls back into the AI synchronously.
        m_creature->RemoveAurasDueToSpell(SPELL_VISCIDUS_SLOWED);
        m_creature->RemoveAurasDueToSpell(SPELL_VISCIDUS_SLOWED_MORE);
        m_creature->RemoveAurasDueToSpell(SPELL_VISCIDUS_FREEZE);

        switch (phase)
        {
            case PHASE_NORMAL:
                m_hitCount = 0;
                DoCastSpellIfCan(nullptr, SPELL_MEMBRANE_VISCIDUS, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
                DoCastSpellIfCan(nullptr, SPELL_VISCIDUS_WEAKNESS, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
                DoCastSpellIfCan(m_creature, SPELL_HATE_TO_ZERO);
                break;
            case PHASE_SLOWED:
            {
                DoScriptText(EMOTE_SLOW, m_creature);
                DoCastSpellIfCan(m_creature, SPELL_VISCIDUS_SLOWED, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
                break;
            }
            case PHASE_SLOWED_MORE:
            {
                DoScriptText(EMOTE_FREEZE, m_creature);
                DoCastSpellIfCan(m_creature, SPELL_VISCIDUS_SLOWED_MORE, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
                break;
            }
            case PHASE_FROZEN:
            {
                // Reset hit count for frozen phase and shattering
                m_hitCount = 0;
                DoScriptText(EMOTE_FROZEN, m_creature);
                DoCastSpellIfCan(m_creature, SPELL_VISCIDUS_FREEZE, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
                break;
            }
            case PHASE_EXPLODED:
            {
                if (m_creature->GetHealthPercent() <= 10.0f)
                    SetPhase(PHASE_SUICIDE);
                else if (DoCastSpellIfCan(m_creature, SPELL_VISCIDUS_EXPLODE, CAST_TRIGGERED|CAST_INTERRUPT_PREVIOUS) == CAST_OK)
                    ResetTimer(VISCIDUS_EXPLODE, 2 * IN_MILLISECONDS);
                else
                    SetPhase(PHASE_NORMAL);
                break;
            }
            case PHASE_REJOIN:
            {
                m_creature->RemoveAurasDueToSpell(SPELL_INVIS_STALKER);
                m_creature->RemoveAurasDueToSpell(SPELL_STUN_SELF);
                m_creature->RemoveAurasDueToSpell(SPELL_INVIS_SELF);

                int32 const stacks = m_summonedGlobs - m_killedGlobs;
                if (stacks)
                {
                    uint32 const health = m_healthBeforeExplosion - m_killedGlobs * (m_creature->GetMaxHealth() / MAX_VISCIDUS_GLOBS);
                    int32 const heal = health - std::min(health, m_creature->GetHealth());
                    m_creature->CastCustomSpell(m_creature, SPELL_VISCIDUS_GROWS, &heal, &stacks, nullptr, TRIGGERED_OLD_TRIGGERED);
                    m_creature->SetHealth(health);
                }
                ResetTimer(VISCIDUS_REJOIN, 1 * IN_MILLISECONDS);
                break;
            }
            case PHASE_SUICIDE:
            {
                DoCastSpellIfCan(m_creature, SPELL_VISCIDUS_SUICIDE_TRIGGER, CAST_TRIGGERED);
                break;
            }
            default:
                break;
        }
    }

    void IncreaseHitCount()
    {
        ++m_hitCount;

        switch (m_phase)
        {
            case PHASE_NORMAL:
            {
                if (m_hitCount == HITCOUNT_SLOW)
                    SetPhase(PHASE_SLOWED);
                break;
            }
            case PHASE_SLOWED:
            {
                if (m_hitCount == HITCOUNT_SLOW_MORE)
                    SetPhase(PHASE_SLOWED_MORE);
                break;
            }
            case PHASE_SLOWED_MORE:
            {
                if (m_hitCount == HITCOUNT_FREEZE)
                    SetPhase(PHASE_FROZEN);
                break;
            }
            case PHASE_FROZEN:
            {
                if (m_hitCount == HITCOUNT_CRACK)
                    DoScriptText(EMOTE_CRACK, m_creature);
                else if (m_hitCount == HITCOUNT_SHATTER)
                    DoScriptText(EMOTE_SHATTER, m_creature);
                else if (m_hitCount == HITCOUNT_EXPLODE)
                    SetPhase(PHASE_EXPLODED);
                break;
            }
            default:
                return;
        }
    }

    void ReceiveAIEvent(AIEventType eventType, Unit* /*sender*/, Unit* /*invoker*/, uint32 /*miscValue*/) override
    {
        if (eventType == AI_EVENT_CUSTOM_A && m_phase == PHASE_FROZEN)
        {
            m_phase = PHASE_NORMAL;
            m_hitCount = 0;
        }
        else if (eventType == AI_EVENT_CUSTOM_B)
        {
            if (m_phase >= PHASE_NORMAL && m_phase < PHASE_FROZEN)
                IncreaseHitCount();
        }
        else if (eventType == AI_EVENT_CUSTOM_C && m_phase == PHASE_FROZEN)
            IncreaseHitCount();
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case VISCIDUS_TOXIN:
            {
                if (Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, nullptr, SELECT_FLAG_PLAYER))
                    if (DoCastSpellIfCan(target, SPELL_SUMMON_TOXIC_SLIME) == CAST_OK)
                        ResetCombatAction(action, 30000);
                break;
            }
            case VISCIDUS_POISON_SHOCK:
            {
                if (DoCastSpellIfCan(nullptr, SPELL_POISON_SHOCK) == CAST_OK)
                    ResetCombatAction(action, urand(7000, 12000));
                break;
            }
            case VISCIDUS_POISON_BOLT_VOLLEY:
            {
                if (DoCastSpellIfCan(nullptr, SPELL_POISONBOLT_VOLLEY) == CAST_OK)
                    ResetCombatAction(action, urand(10000, 15000));
                break;
            }
            default:
                break;
        }
    }

    void HandleExplode()
    {
        m_healthBeforeExplosion = m_creature->GetHealth();
        m_expectedGlobs = GetViscidusGlobCount(*m_creature);
        m_summonedGlobs = 0;
        m_killedGlobs = 0;
        m_waitingForGlobs = true;
        DoCastSpellIfCan(nullptr, SPELL_INVIS_SELF, CAST_TRIGGERED);
        DoCastSpellIfCan(nullptr, SPELL_INVIS_STALKER, CAST_TRIGGERED);
        DoCastSpellIfCan(nullptr, SPELL_STUN_SELF, CAST_TRIGGERED);
        m_creature->RemoveAurasDueToSpell(SPELL_MEMBRANE_VISCIDUS);
        m_creature->RemoveAurasDueToSpell(SPELL_VISCIDUS_WEAKNESS);

        int32 const globCount = m_expectedGlobs;
        if (globCount && m_creature->CastCustomSpell(m_creature, SPELL_SUMMON_GLOBS, &globCount, nullptr, nullptr,
                                                    TRIGGERED_OLD_TRIGGERED) == SPELL_CAST_OK)
        {
            ResetTimer(VISCIDUS_ACCELERATE_GLOBS, 4 * IN_MILLISECONDS);
            ResetTimer(VISCIDUS_GLOB_TIMEOUT, 2 * MINUTE * IN_MILLISECONDS);
        }
        else
            FinishGlobPhase();
    }

    void AccelerateGlobs()
    {
        m_waitingForGlobs = false;
        if (m_activeGlobs.empty())
        {
            FinishGlobPhase();
            return;
        }

        for (ObjectGuid guid : m_activeGlobs)
            if (Creature* glob = m_creature->GetMap()->GetCreature(guid))
                glob->CastSpell(nullptr, SPELL_GLOB_SPEED, TRIGGERED_OLD_TRIGGERED);
    }

    void CheckGlobsFinished()
    {
        // Destination summons may be processed after the parent spell returns.
        if (m_activeGlobs.empty() && (!m_waitingForGlobs || m_summonedGlobs == m_expectedGlobs))
            FinishGlobPhase();
    }

    void FinishGlobPhase()
    {
        DisableTimer(VISCIDUS_ACCELERATE_GLOBS);
        DisableTimer(VISCIDUS_GLOB_TIMEOUT);
        // Despawned or stalled globs restore their share of health.
        DespawnGlobs();
        SetPhase(PHASE_REJOIN);
    }

    void HandleRejoin()
    {
        if (m_expectedGlobs && m_killedGlobs == m_expectedGlobs)
            SetPhase(PHASE_SUICIDE);
        else
            SetPhase(PHASE_NORMAL);
    }
};

struct ViscidusFreeze : public AuraScript
{
    void OnApply(Aura* aura, bool apply) const override
    {
        if (aura->GetEffIndex() == EFFECT_INDEX_1 && !apply)
            if (Unit* target = aura->GetTarget())
                target->AI()->SendAIEvent(AI_EVENT_CUSTOM_A, target, target);
    }

    SpellAuraProcResult OnProc(Aura* aura, ProcExecutionData& procData) const override
    {
        if (aura->GetEffIndex() == EFFECT_INDEX_1 &&
            (procData.procFlags & (PROC_FLAG_TAKE_MELEE_SWING | PROC_FLAG_TAKE_MELEE_ABILITY)) &&
            (procData.procExtra & (PROC_EX_NORMAL_HIT | PROC_EX_CRITICAL_HIT)))
            if (Unit* target = aura->GetTarget())
                target->AI()->SendAIEvent(AI_EVENT_CUSTOM_C, target, target);
        return SPELL_AURA_PROC_OK;
    }
};

struct ViscidusExplode : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            Unit* caster = spell->GetCaster();
            if (caster)
                DoScriptText(EMOTE_EXPLODE, caster);
        }
    }
};

struct SummonToxicSlime : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0 && spell->GetUnitTarget())
            spell->GetUnitTarget()->CastSpell(nullptr, SPELL_SUMMON_TOXIC_SLIME_2, TRIGGERED_OLD_TRIGGERED, nullptr, nullptr,
                                             spell->GetCaster()->GetObjectGuid());
    }
};

struct ViscidusDespawnAdds : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        if (!spell->GetUnitTarget())
            return;

        if (spell->GetUnitTarget()->GetTypeId() != TYPEID_UNIT)
            return;

        ((Creature*)spell->GetUnitTarget())->ForcedDespawn();
    }
};

struct ViscidusSuicideTrigger : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        if (!spell->GetUnitTarget())
            return;

        if (spell->GetUnitTarget()->GetTypeId() != TYPEID_UNIT)
            return;

        spell->GetUnitTarget()->CastSpell(nullptr, SPELL_VISCIDUS_SUICIDE, TRIGGERED_OLD_TRIGGERED);
    }
};

struct ViscidusSummonGlobs : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (!spell->GetUnitTarget())
                return;

            Unit* target = spell->GetUnitTarget();
            int32 const snapshotCount = spell->m_currentBasePoints[EFFECT_INDEX_0];
            uint32 const globeCount = snapshotCount > 0 ? std::min<uint32>(snapshotCount, MAX_VISCIDUS_GLOBS) : GetViscidusGlobCount(*target);

            for (uint32 i = 0; i < globeCount; ++i)
                target->CastSpell(target, auiGlobSummonSpells[i], TRIGGERED_OLD_TRIGGERED);
        }
    }
};

struct ViscidusShrinks : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (!spell->GetUnitTarget())
                return;

            Unit* target = spell->GetUnitTarget();
            target->CastSpell(target, SPELL_VISCIDUS_SHRINKS_1, TRIGGERED_OLD_TRIGGERED);
        }
    }
};

struct RejoinViscidus : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (!spell->GetUnitTarget())
                return;
        }
    }
};

struct ViscidusGrows : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_1)
        {
            if (!spell->GetUnitTarget())
                return;

            Unit* target = spell->GetUnitTarget();
            for (int32 i = 0; i < spell->m_currentBasePoints[EFFECT_INDEX_1]; ++i)
                target->RemoveAuraStack(SPELL_VISCIDUS_SHRINKS_1);
        }
    }
};

struct ViscidusFrostWeakness : public AuraScript
{
    SpellAuraProcResult OnProc(Aura* aura, ProcExecutionData& procData) const override
    {
        if (Unit* target = aura->GetTarget())
        {
            if (procData.spell)
            {
                if (procData.spell->GetSchoolMask() == SPELL_SCHOOL_MASK_FROST)
                    target->AI()->SendAIEvent(AI_EVENT_CUSTOM_B, target, target);
            }
        }
        return SPELL_AURA_PROC_OK;
    }
};

void AddSC_boss_viscidus()
{
    Script* pNewScript = new Script;
    pNewScript->Name = "boss_viscidus";
    pNewScript->GetAI = &GetNewAIInstance<boss_viscidusAI>;
    pNewScript->RegisterSelf();

    RegisterSpellScript<ViscidusFreeze>("spell_viscidus_freeze");
    RegisterSpellScript<ViscidusExplode>("spell_viscidus_explode");
    RegisterSpellScript<SummonToxicSlime>("spell_summon_toxic_slime");
    RegisterSpellScript<ViscidusDespawnAdds>("spell_viscidus_despawn_adds");
    RegisterSpellScript<ViscidusSuicideTrigger>("spell_viscidus_suicide");
    RegisterSpellScript<ViscidusSummonGlobs>("spell_viscidus_summon_globs");
    RegisterSpellScript<ViscidusShrinks>("spell_viscidus_shrinks");
    RegisterSpellScript<RejoinViscidus>("spell_rejoin_viscidus");
    RegisterSpellScript<ViscidusGrows>("spell_viscidus_grows");
    RegisterSpellScript<ViscidusFrostWeakness>("spell_viscidus_frost_weakness");
}
