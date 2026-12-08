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
SDName: Boss_Grobbulus
SD%Complete: 100
SDComment:
SDCategory: Naxxramas
EndScriptData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "naxxramas.h"

enum
{
    SPELL_SLIME_STREAM              = 28137,
    SPELL_EMBALMING_CLOUD           = 28322,
    SPELL_MUTAGEN_EXPLOSION         = 28206,
    SPELL_POISON_CLOUD              = 28240,
    SPELL_SLIME_SPRAY               = 28157,
    SPELL_BERSERK                   = 26662,
};

static constexpr auto InjectionInterval = 13s;
static constexpr auto FastInjectionInterval = 7s;
static constexpr auto PoisonCloudInterval = 15s;
static constexpr uint32 SlimeStreamPullGrace = 5000;
static constexpr uint32 SlimeStreamInterval = 1500;

enum GrobbulusActions
{
    GROBBULUS_ACCELERATE_INJECTION,
    GROBBULUS_INJECTION,
    GROBBULUS_POISON_CLOUD,
    GROBBULUS_SLIME_SPRAY,
    GROBBULUS_BERSERK,
    GROBBULUS_ACTION_MAX,
};

struct boss_grobbulusAI : public BossAI
{
    boss_grobbulusAI(Creature* creature) : BossAI(creature, GROBBULUS_ACTION_MAX),
        m_instance(static_cast<instance_naxxramas*>(creature->GetInstanceData()))
    {
        SetDataType(TYPE_GROBBULUS);
        AddTimerlessCombatAction(GROBBULUS_ACCELERATE_INJECTION, true);
        AddCombatAction(GROBBULUS_INJECTION, InjectionInterval);
        AddCombatAction(GROBBULUS_POISON_CLOUD, PoisonCloudInterval);
        AddCombatAction(GROBBULUS_SLIME_SPRAY, 20s, 30s);
        AddCombatAction(GROBBULUS_BERSERK, 12min);
    }

    void Reset() override
    {
        BossAI::Reset();
        // Combat actions own these timers even if the world still has the legacy spell list.
        m_creature->SetSpellList(0);
        m_pullGrace = SlimeStreamPullGrace;
        m_slimeStreamTimer = SlimeStreamInterval;
        m_slimeStreamVictim = ObjectGuid();
    }

    void Aggro(Unit* who) override
    {
        BossAI::Aggro(who);
        m_slimeStreamVictim = who ? who->GetObjectGuid() : ObjectGuid();
    }

    void JustSummoned(Creature* summon) override
    {
        if (m_instance)
            m_instance->HandleGrobbulusSummon(*summon);
    }

    void SpellHitTarget(Unit* target, SpellEntry const* spellInfo, SpellMissInfo missInfo) override
    {
        if (spellInfo->Id != SPELL_SLIME_SPRAY || missInfo != SPELL_MISS_NONE || !target->IsPlayer())
            return;

        if (m_instance && m_instance->GetData(TYPE_GROBBULUS) != IN_PROGRESS)
            return;

        // Use the impact position even when the spray killed the player.
        m_creature->SummonCreature(NPC_FALLOUT_SLIME, target->GetPositionX(), target->GetPositionY(),
            target->GetPositionZ(), target->GetOrientation(), TEMPSPAWN_TIMED_OOC_OR_DEAD_DESPAWN, 10 * IN_MILLISECONDS);
    }

    void UpdateAI(uint32 diff) override
    {
        BossAI::UpdateAI(diff);
        if (!m_creature->IsInCombat() || !m_creature->IsAlive())
            return;

        m_pullGrace -= std::min(diff, m_pullGrace);
        Unit* victim = m_creature->GetVictim();
        ObjectGuid const victimGuid = victim && victim->IsAlive() ? victim->GetObjectGuid() : ObjectGuid();
        if (!victimGuid || victimGuid != m_slimeStreamVictim || m_creature->CanReachWithMeleeAttack(victim))
        {
            m_slimeStreamVictim = victimGuid;
            m_slimeStreamTimer = SlimeStreamInterval;
            return;
        }

        m_slimeStreamTimer -= std::min(diff, m_slimeStreamTimer);
        if (!m_pullGrace && !m_slimeStreamTimer && CanExecuteCombatAction() &&
            DoCastSpellIfCan(nullptr, SPELL_SLIME_STREAM) == CAST_OK)
            m_slimeStreamTimer = SlimeStreamInterval;
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case GROBBULUS_ACCELERATE_INJECTION:
                if (m_creature->GetHealthPercent() <= 30.0f)
                {
                    ReduceTimer(GROBBULUS_INJECTION, FastInjectionInterval);
                    DisableCombatAction(action);
                }
                break;
            case GROBBULUS_INJECTION:
            {
                Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, SPELL_MUTATING_INJECTION,
                    SELECT_FLAG_PLAYER | SELECT_FLAG_SKIP_TANK | SELECT_FLAG_NOT_AURA | SELECT_FLAG_NOT_IMMUNE);
                if (target && DoCastSpellIfCan(target, SPELL_MUTATING_INJECTION) == CAST_OK)
                    ResetCombatAction(action, m_creature->GetHealthPercent() <= 30.0f ? FastInjectionInterval : InjectionInterval);
                else
                    ResetCombatAction(action, 1s);
                break;
            }
            case GROBBULUS_POISON_CLOUD:
                if (DoCastSpellIfCan(nullptr, SPELL_POISON_CLOUD) == CAST_OK)
                    ResetCombatAction(action, PoisonCloudInterval);
                break;
            case GROBBULUS_SLIME_SPRAY:
                if (DoCastSpellIfCan(nullptr, SPELL_SLIME_SPRAY) == CAST_OK)
                    ResetCombatAction(action, RandomTimer(20s, 30s));
                break;
            case GROBBULUS_BERSERK:
                if (DoCastSpellIfCan(nullptr, SPELL_BERSERK) == CAST_OK)
                    DisableCombatAction(action);
                break;
        }
    }

private:
    instance_naxxramas* const m_instance;
    uint32 m_pullGrace = SlimeStreamPullGrace;
    uint32 m_slimeStreamTimer = SlimeStreamInterval;
    ObjectGuid m_slimeStreamVictim;
};

// 28169 - Mutating Injection
struct MutatingInjection : public AuraScript
{
    void OnApply(Aura* aura, bool apply) const override
    {
        if (apply)
            return;

        uint32 explosion;
        switch (aura->GetRemoveMode())
        {
            case AURA_REMOVE_BY_EXPIRE: explosion = SPELL_EMBALMING_CLOUD; break;
            case AURA_REMOVE_BY_DISPEL: explosion = SPELL_MUTAGEN_EXPLOSION; break;
            default: return;
        }

        Unit* target = aura->GetTarget();
        Unit* caster = aura->GetCaster();
        if (!target || !target->IsAlive() || !caster || !caster->IsAlive() ||
            caster->GetEntry() != NPC_GROBBULUS || !caster->IsInMap(target))
            return;

        InstanceData* instance = caster->GetInstanceData();
        if (!instance || instance->GetData(TYPE_GROBBULUS) != IN_PROGRESS)
            return;

        // The infected player's position is the origin. The triggering aura retains Grobbulus as the original caster.
        target->CastSpell(target, SPELL_POISON_CLOUD, TRIGGERED_OLD_TRIGGERED, nullptr, aura);
        target->CastSpell(target, explosion, TRIGGERED_OLD_TRIGGERED, nullptr, aura);
    }
};

void AddSC_boss_grobbulus()
{
    Script* newScript = new Script;
    newScript->Name = "boss_grobbulus";
    newScript->GetAI = &GetNewAIInstance<boss_grobbulusAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<MutatingInjection>("spell_grobbulus_mutating_injection");
}
