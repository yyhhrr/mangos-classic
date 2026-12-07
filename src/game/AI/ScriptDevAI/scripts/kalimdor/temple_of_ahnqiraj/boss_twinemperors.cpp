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
SDName: Boss_Twinemperors
SD%Complete: 95
SDComment: Timers
SDCategory: Temple of Ahn'Qiraj
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "temple_of_ahnqiraj.h"
#include "AI/ScriptDevAI/base/CombatAI.h"
#include "Spells/Scripts/SpellScript.h"

enum
{
    // yells
    SAY_VEKLOR_AGGRO_1          = -1531019,
    SAY_VEKLOR_AGGRO_2          = -1531020,
    SAY_VEKLOR_AGGRO_3          = -1531021,
    SAY_VEKLOR_AGGRO_4          = -1531022,
    SAY_VEKLOR_SLAY             = 11453,
    SAY_VEKLOR_DEATH            = -1531024,
    SAY_VEKLOR_SPECIAL          = -1531025,

    SAY_VEKNILASH_AGGRO_1       = -1531026,
    SAY_VEKNILASH_AGGRO_2       = -1531027,
    SAY_VEKNILASH_AGGRO_3       = -1531028,
    SAY_VEKNILASH_AGGRO_4       = -1531029,
    SAY_VEKNILASH_SLAY          = -1531030,
    SAY_VEKNILASH_DEATH         = -1531031,
    SAY_VEKNILASH_SPECIAL       = -1531032,

    // common spells
    SPELL_TWIN_TELEPORT         = 799,
    SPELL_TWIN_TELEPORT_STUN    = 800,
    SPELL_HEAL_BROTHER          = 7393,
    SPELL_TWIN_TELEPORT_VISUAL  = 26638,

    // veklor spells
    SPELL_ARCANE_BURST          = 568,
    SPELL_SHADOW_BOLT           = 26006,
    SPELL_BLIZZARD              = 26607,
    SPELL_FRENZY                = 27897,

    // veknilash spells
    SPELL_UPPERCUT              = 26007,
    SPELL_UNBALANCING_STRIKE    = 26613,
    SPELL_BERSERK               = 27680,
    SPELL_DOUBLE_ATTACK         = 18943,

    FACTION_HOSTILE             = 16,
};

namespace
{
constexpr float TWIN_TELEPORT_THREAT = 2000.0f;
constexpr float TWIN_TELEPORT_TARGET_RANGE = 100.0f;
constexpr float TWIN_HEAL_RANGE = 60.0f;
}

enum EmperorActions
{
    EMPEROR_BERSERK,
    EMPEROR_BUG_ABILITY,
    EMPEROR_ACTION_MAX,
    EMPEROR_TELEPORT_DELAY = 10,
};

struct boss_twin_emperorsAI : public CombatAI
{
    boss_twin_emperorsAI(Creature* creature, uint32 actionCount, bool usesMelee) :
        CombatAI(creature, actionCount),
        m_instance(static_cast<instance_temple_of_ahnqiraj*>(creature->GetInstanceData())),
        m_usesMelee(usesMelee)
    {
        AddCombatAction(EMPEROR_BERSERK, 15u * MINUTE * IN_MILLISECONDS);
        AddCombatAction(EMPEROR_BUG_ABILITY, urand(7000, 14000));
        AddCustomAction(EMPEROR_TELEPORT_DELAY, true, [&]() { HandleDelayedAttack(); }, TIMER_COMBAT_COMBAT);
    }

    instance_temple_of_ahnqiraj* m_instance;
    bool const m_usesMelee;

    Creature* GetBrother() const
    {
        return m_instance ? m_instance->GetSingleCreatureFromStorage(
            m_creature->GetEntry() == NPC_VEKLOR ? NPC_VEKNILASH : NPC_VEKLOR) : nullptr;
    }

    void Reset() override
    {
        CombatAI::Reset();
        SetCombatScriptStatus(false);
        SetCombatMovement(true);
        SetMeleeEnabled(m_usesMelee);
    }

    void DamageTaken(Unit* /*dealer*/, uint32& damage, DamageEffectType /*type*/, SpellEntry const* /*spell*/) override
    {
        if (m_instance)
            m_instance->ApplyTwinDamage(*m_creature, damage);
    }

    void HealedBy(Unit* /*healer*/, uint32& /*amount*/) override
    {
        if (m_instance)
            m_instance->ApplyTwinHealing(*m_creature);
    }

    void AttackStart(Unit* who) override
    {
        if (m_instance && (m_instance->GetData(TYPE_TWINS) == FAIL || m_instance->GetData(TYPE_TWINS) == DONE))
            return;

        CombatAI::AttackStart(who);
    }

    void Aggro(Unit* /*who*/) override
    {
        if (m_instance)
            m_instance->SetData(TYPE_TWINS, IN_PROGRESS);
    }

    void JustDied(Unit* killer) override
    {
        if (Creature* brother = GetBrother(); brother && brother->IsAlive())
        {
            if (!killer || !killer->GetBeneficiaryPlayer())
                if (Player* recipient = m_creature->GetOriginalLootRecipient())
                    killer = recipient;

            if (!brother->HasLootRecipient())
                brother->SetLootRecipient(killer);
            Unit::Kill(killer, brother, INSTAKILL, nullptr, false, false);
        }
    }

    void EnterEvadeMode() override
    {
        m_creature->SetCombatStartPosition(m_creature->GetRespawnPosition());
        CombatAI::EnterEvadeMode();
    }

    void JustReachedHome() override
    {
        CombatAI::JustReachedHome();
        m_creature->SetHealth(m_creature->GetMaxHealth());
    }

    void StartDelayedAttack()
    {
        m_creature->CastStop(SPELL_TWIN_TELEPORT);
        SetCombatScriptStatus(true);
        SetMeleeEnabled(false);
        SetCombatMovement(false, true);
        m_creature->SetTarget(nullptr);
        ResetTimer(EMPEROR_TELEPORT_DELAY, 2000);
    }

    void AddTeleportThreat()
    {
        Player* nearest = nullptr;
        float distance = TWIN_TELEPORT_TARGET_RANGE;
        for (auto const& reference : m_creature->GetMap()->GetPlayers())
        {
            Player* player = reference.getSource();
            if (!player || !player->IsAlive() || player->IsGameMaster() || !m_creature->CanAttack(player))
                continue;

            float const playerDistance = m_creature->GetDistance(player, true, DIST_CALC_NONE);
            if (playerDistance < distance && m_creature->IsWithinLOSInMap(player))
            {
                distance = playerDistance;
                nearest = player;
            }
        }

        if (nearest)
        {
            m_creature->SetInCombatWith(nearest);
            nearest->SetInCombatWith(m_creature);
            m_creature->AddThreat(nearest, TWIN_TELEPORT_THREAT);
        }
    }

    void HandleDelayedAttack()
    {
        SetCombatScriptStatus(false);
        SetMeleeEnabled(m_usesMelee);
        SetCombatMovement(true);
    }

    // Return true, if succeeded
    virtual bool DoHandleBugAbility() = 0;
    virtual bool DoHandleBerserk() = 0;

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case EMPEROR_BERSERK:
            {
                if (DoHandleBerserk())
                    DisableCombatAction(action);
                break;
            }
            case EMPEROR_BUG_ABILITY:
            {
                if (DoHandleBugAbility())
                    ResetCombatAction(action, urand(10000, 17000));
                break;
            }
        }
    }
};

enum VeknilashActions
{
    VEKNILASH_UPPERCUT = EMPEROR_ACTION_MAX,
    VEKNILASH_UNBALANCING_STRIKE,
    VEKNILASH_HEAL_BROTHER,
    VEKNILASH_ACTION_MAX,
};

struct boss_veknilashAI : public boss_twin_emperorsAI
{
    boss_veknilashAI(Creature* creature) : boss_twin_emperorsAI(creature, VEKNILASH_ACTION_MAX, true)
    {
        AddCombatAction(VEKNILASH_UPPERCUT, urand(14000, 29000));
        AddCombatAction(VEKNILASH_UNBALANCING_STRIKE, urand(8000, 18000));
        AddCombatAction(VEKNILASH_HEAL_BROTHER, 1500u);
    }

    void Reset() override
    {
        boss_twin_emperorsAI::Reset();

        DoCastSpellIfCan(nullptr, SPELL_DOUBLE_ATTACK, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void Aggro(Unit* who) override
    {
        boss_twin_emperorsAI::Aggro(who);

        switch (urand(0, 3))
        {
            case 0: DoScriptText(SAY_VEKNILASH_AGGRO_1, m_creature); break;
            case 1: DoScriptText(SAY_VEKNILASH_AGGRO_2, m_creature); break;
            case 2: DoScriptText(SAY_VEKNILASH_AGGRO_3, m_creature); break;
            case 3: DoScriptText(SAY_VEKNILASH_AGGRO_4, m_creature); break;
        }
    }

    void KilledUnit(Unit* /*victim*/) override
    {
        DoScriptText(SAY_VEKNILASH_SLAY, m_creature);
    }

    void JustDied(Unit* killer) override
    {
        boss_twin_emperorsAI::JustDied(killer);

        DoScriptText(SAY_VEKNILASH_DEATH, m_creature);
    }

    bool DoHandleBugAbility() override
    {
        return DoCastSpellIfCan(nullptr, SPELL_MUTATE_BUG) == CAST_OK;
    }

    bool DoHandleBerserk() override
    {
        return DoCastSpellIfCan(nullptr, SPELL_BERSERK) == CAST_OK;
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case VEKNILASH_UPPERCUT:
            {
                if (Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, SPELL_UPPERCUT, SELECT_FLAG_IN_MELEE_RANGE))
                {
                    if (DoCastSpellIfCan(target, SPELL_UPPERCUT) == CAST_OK)
                        ResetCombatAction(action, urand(15000, 30000));
                }
                break;
            }
            case VEKNILASH_UNBALANCING_STRIKE:
            {
                if (DoCastSpellIfCan(m_creature->GetVictim(), SPELL_UNBALANCING_STRIKE) == CAST_OK)
                    ResetCombatAction(action, urand(8000, 20000));
                break;
            }
            case VEKNILASH_HEAL_BROTHER:
            {
                if (Creature* brother = GetBrother(); brother && brother->IsAlive() &&
                    m_creature->IsWithinDistInMap(brother, TWIN_HEAL_RANGE) &&
                    m_creature->GetHealth() < m_creature->GetMaxHealth())
                    m_creature->CastSpell(nullptr, SPELL_HEAL_BROTHER, TRIGGERED_OLD_TRIGGERED);
                ResetCombatAction(action, 1500);
                break;
            }
            default:
                boss_twin_emperorsAI::ExecuteAction(action);
                break;
        }
    }
};

enum VeklorActions
{
    VEKLOR_SHADOWBOLT = EMPEROR_ACTION_MAX,
    VEKLOR_BLIZZARD,
    VEKLOR_ARCANE_BURST,
    VEKLOR_TELEPORT,
    VEKLOR_ACTION_MAX,
};

struct boss_veklorAI : public boss_twin_emperorsAI
{
    boss_veklorAI(Creature* creature) : boss_twin_emperorsAI(creature, VEKLOR_ACTION_MAX, false)
    {
        AddCombatAction(VEKLOR_SHADOWBOLT, 1000u);
        AddCombatAction(VEKLOR_BLIZZARD, urand(15000, 20000));
        AddCombatAction(VEKLOR_ARCANE_BURST, 1000u);
        AddCombatAction(VEKLOR_TELEPORT, 30000, 40000);
        AddOnKillText(SAY_VEKLOR_SLAY);
    }

    void Reset() override
    {
        boss_twin_emperorsAI::Reset();

        m_attackDistance = 40.f;
    }

    void Aggro(Unit* who) override
    {
        boss_twin_emperorsAI::Aggro(who);

        switch (urand(0, 3))
        {
            case 0: DoScriptText(SAY_VEKLOR_AGGRO_1, m_creature); break;
            case 1: DoScriptText(SAY_VEKLOR_AGGRO_2, m_creature); break;
            case 2: DoScriptText(SAY_VEKLOR_AGGRO_3, m_creature); break;
            case 3: DoScriptText(SAY_VEKLOR_AGGRO_4, m_creature); break;
        }
    }

    void JustDied(Unit* killer) override
    {
        boss_twin_emperorsAI::JustDied(killer);

        DoScriptText(SAY_VEKLOR_DEATH, m_creature);
    }

    void SpellHit(Unit* /*caster*/, const SpellEntry* spellInfo) override
    {
        if (spellInfo->Id != SPELL_TWIN_TELEPORT)
            return;

        Creature* brother = GetBrother();
        if (!brother || !brother->IsAlive() || !brother->IsInCombat())
            return;

        auto& brotherAI = static_cast<boss_twin_emperorsAI&>(*brother->AI());
        Position const casterPosition = m_creature->GetPosition();
        Position const brotherPosition = brother->GetPosition();
        StartDelayedAttack();
        brotherAI.StartDelayedAttack();
        TeleportTwin(*m_creature, brotherPosition);
        TeleportTwin(*brother, casterPosition);
        AddTeleportThreat();
        brotherAI.AddTeleportThreat();
    }

    void TeleportTwin(Creature& twin, Position const& position)
    {
        twin.AI()->DoResetThreat();
        twin.NearTeleportTo(position.x, position.y, position.z, position.o, true);
        twin.CastSpell(nullptr, SPELL_TWIN_TELEPORT_VISUAL, TRIGGERED_OLD_TRIGGERED);
        twin.CastSpell(nullptr, SPELL_TWIN_TELEPORT_STUN, TRIGGERED_OLD_TRIGGERED);
    }

    bool DoHandleBugAbility() override
    {
        return DoCastSpellIfCan(nullptr, SPELL_EXPLODE_BUG) == CAST_OK;
    }

    bool DoHandleBerserk() override
    {
        return DoCastSpellIfCan(nullptr, SPELL_FRENZY) == CAST_OK;
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case VEKLOR_SHADOWBOLT:
            {
                if (DoCastSpellIfCan(m_creature->GetVictim(), SPELL_SHADOW_BOLT) == CAST_OK)
                    ResetCombatAction(action, 2000);
                break;
            }
            case VEKLOR_BLIZZARD:
            {
                if (Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, SPELL_BLIZZARD, SELECT_FLAG_PLAYER))
                    if (DoCastSpellIfCan(target, SPELL_BLIZZARD) == CAST_OK)
                        ResetCombatAction(action, urand(15000, 30000));
                break;
            }
            case VEKLOR_ARCANE_BURST:
            {
                if (m_creature->SelectAttackingTarget(ATTACKING_TARGET_TOPAGGRO, 0, SPELL_ARCANE_BURST, SELECT_FLAG_PLAYER | SELECT_FLAG_USE_EFFECT_RADIUS))
                    if (DoCastSpellIfCan(nullptr, SPELL_ARCANE_BURST) == CAST_OK)
                        ResetCombatAction(action, 5000);
                break;
            }
            case VEKLOR_TELEPORT:
            {
                if (DoCastSpellIfCan(nullptr, SPELL_TWIN_TELEPORT) == CAST_OK)
                    ResetCombatAction(action, urand(30000, 40000));
                break;
            }
            default:
                boss_twin_emperorsAI::ExecuteAction(action);
                break;
        }
    }
};

struct TwinBugSpell : public SpellScript, public AuraScript
{
    bool OnCheckTarget(Spell const* /*spell*/, Unit* target, SpellEffectIndex /*effect*/) const override
    {
        return (target->GetEntry() == NPC_QIRAJI_SCARAB || target->GetEntry() == NPC_QIRAJI_SCORPION) &&
            target->IsAlive() && !target->HasAura(SPELL_MUTATE_BUG) && !target->HasAura(SPELL_EXPLODE_BUG);
    }

    void OnApply(Aura* aura, bool apply) const override
    {
        if (aura->GetEffIndex() != EFFECT_INDEX_0 || !aura->GetTarget()->IsCreature())
            return;

        auto* bug = static_cast<Creature*>(aura->GetTarget());
        bool const mutated = aura->GetId() == SPELL_MUTATE_BUG;
        if (apply)
        {
            if (bug->GetMapId() == 531)
                if (auto* instance = static_cast<instance_temple_of_ahnqiraj*>(bug->GetInstanceData()))
                    instance->TrackTwinBug(*bug);

            bug->SetFactionTemporary(FACTION_HOSTILE, TEMPFACTION_RESTORE_RESPAWN | TEMPFACTION_RESTORE_REACH_HOME);
            if (mutated && bug->AI())
            {
                bug->AI()->DoCastSpellIfCan(nullptr, SPELL_VIRULENT_POISON, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
                bug->SetInCombatWithZone();
                bug->AI()->AttackClosestEnemy();
            }
            return;
        }

        if (mutated)
            bug->RemoveAurasDueToSpell(SPELL_VIRULENT_POISON);

        bug->ClearTemporaryFaction();
        if (aura->GetRemoveMode() != AURA_REMOVE_BY_DEATH && bug->IsAlive() && bug->IsInCombat())
        {
            bug->CombatStop(true);
            bug->GetMotionMaster()->MoveTargetedHome(true, true);
        }
    }
};

void AddSC_boss_twinemperors()
{
    Script* pNewScript = new Script;
    pNewScript->Name = "boss_veknilash";
    pNewScript->GetAI = &GetNewAIInstance<boss_veknilashAI>;
    pNewScript->RegisterSelf();

    pNewScript = new Script;
    pNewScript->Name = "boss_veklor";
    pNewScript->GetAI = &GetNewAIInstance<boss_veklorAI>;
    pNewScript->RegisterSelf();

    RegisterSpellScript<TwinBugSpell>("spell_mutate_bug");
    RegisterSpellScript<TwinBugSpell>("spell_explode_bug");
}
