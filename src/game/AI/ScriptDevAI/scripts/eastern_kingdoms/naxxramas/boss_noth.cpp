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
SDName: Boss_Noth
SD%Complete: 100
SDComment:
SDCategory: Naxxramas
EndScriptData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Entities/TemporarySpawn.h"
#include "naxxramas.h"

enum
{
    SAY_AGGRO1                          = 13061,
    SAY_AGGRO2                          = 13062,
    SAY_AGGRO3                          = 13063,
    SAY_SUMMON                          = 13067,
    SAY_SLAY1                           = 13065,
    SAY_SLAY2                           = 13066,
    SAY_DEATH                           = 13064,

    SPELL_TELEPORT                      = 29216,
    SPELL_TELEPORT_RETURN               = 29231,

    SPELL_BLINK_1                       = 29208,
    SPELL_BLINK_2                       = 29209,
    SPELL_BLINK_3                       = 29210,
    SPELL_BLINK_4                       = 29211,

    SPELL_CRIPPLE                       = 29212,
    SPELL_IMMUNE_ALL                    = 29230,            // Cast during balcony phase to make Noth unattackable

    SPELL_SUMMON_WARRIOR_1              = 29247,            // Summon NPC 16984 (Plagued Warrior)
    SPELL_SUMMON_WARRIOR_2              = 29248,
    SPELL_SUMMON_WARRIOR_3              = 29249,

    // SW corner
    SPELL_SUMMON_CHAMP01                = 29217,            // Summon NPC 16983 (Plagued Champion)
    SPELL_SUMMON_CHAMP02                = 29227,

    // NW corner
    SPELL_SUMMON_CHAMP03                = 29224,
    SPELL_SUMMON_CHAMP04                = 29225,

    // NE corner
    SPELL_SUMMON_CHAMP05                = 29258,
    SPELL_SUMMON_CHAMP06                = 29262,

    // West
    SPELL_SUMMON_CHAMP07                = 29255,
    SPELL_SUMMON_CHAMP08                = 29257,
    SPELL_SUMMON_CHAMP09                = 29267,
    SPELL_SUMMON_CHAMP10                = 29238,

    // NE-NW corner
    SPELL_SUMMON_GUARD01                = 29226,            // Summon NPC 16981 (Plagued Guardian)
    SPELL_SUMMON_GUARD02                = 29239,

    // SW corner
    SPELL_SUMMON_GUARD03                = 29256,
    SPELL_SUMMON_GUARD04                = 29268,

    SPELL_SUMMON_SKELETONS              = 29252,            // Periodic trigger aura that controls spawning of adds

    // West
    SPELL_SUMMON_CONSTR01               = 29269,            // Summon NPC 16982 (Plagued Construct)
    // NE Corner
    SPELL_SUMMON_CONSTR02               = 29240,

    NPC_NOTH                            = 15954,
    NPC_PLAGUED_GUARDIAN                = 16981,
    NPC_PLAGUED_CONSTRUCT               = 16982,
    NPC_PLAGUED_CHAMPION                = 16983,
    NPC_PLAGUED_WARRIOR                 = 16984,
};

enum NothPhase
{
    PHASE_GROUND,
    PHASE_TELEPORTING,
    PHASE_BALCONY,
};

static constexpr uint32 balconyTimeouts[] = { 70000, 97000, 120000 };
static constexpr uint32 balconyWaveIntervals[] = { 30000, 45000, 60000 };
static constexpr uint32 groundDurations[] = { 110000, 180000 };

static uint32 const spellSummonPlaguedChampionSWList[2] = { SPELL_SUMMON_CHAMP01, SPELL_SUMMON_CHAMP02 };
static uint32 const spellSummonPlaguedChampionNWList[2] = { SPELL_SUMMON_CHAMP03, SPELL_SUMMON_CHAMP04 };
static uint32 const spellSummonPlaguedChampionNEList[2] = { SPELL_SUMMON_CHAMP05, SPELL_SUMMON_CHAMP06 };
static uint32 const spellSummonPlaguedChampionWestList[4] = { SPELL_SUMMON_CHAMP07, SPELL_SUMMON_CHAMP08, SPELL_SUMMON_CHAMP09, SPELL_SUMMON_CHAMP10 };

static uint32 const spellSummonPlaguedGuardianNENWList[2] = { SPELL_SUMMON_GUARD01, SPELL_SUMMON_GUARD02 };
static uint32 const spellSummonPlaguedGuardianSWList[2] = { SPELL_SUMMON_GUARD03, SPELL_SUMMON_GUARD04 };

enum NothActions
{
    NOTH_PHASE_BALCONY,
    NOTH_PHASE_GROUND,
    NOTH_SUMMON,
    NOTH_ACTION_MAX,
};

struct boss_nothAI : public BossAI
{
    boss_nothAI(Creature* creature) : BossAI(creature, NOTH_ACTION_MAX)
    {
        SetDataType(TYPE_NOTH);
        AddOnKillText(SAY_SLAY1, SAY_SLAY1);
        AddOnDeathText(SAY_DEATH);
        AddCombatAction(NOTH_SUMMON, 12u * IN_MILLISECONDS);
        AddCombatAction(NOTH_PHASE_BALCONY, 90s);
        AddCombatAction(NOTH_PHASE_GROUND, true);
    }

    void Reset() override
    {
        ResetEncounter();
        BossAI::Reset();
    }

    void JustSummoned(Creature* summoned) override
    {
        switch (summoned->GetEntry())
        {
            case NPC_PLAGUED_GUARDIAN:
            case NPC_PLAGUED_CONSTRUCT:
            case NPC_PLAGUED_CHAMPION:
            case NPC_PLAGUED_WARRIOR:
                break;
            default:
                return;
        }

        ObjectGuid const guid = summoned->GetObjectGuid();
        if (!m_summons.insert(guid).second)
            return;

        if (m_phase == PHASE_BALCONY && summoned->GetEntry() != NPC_PLAGUED_WARRIOR)
            m_balconySummons.insert(guid);
        summoned->SetInCombatWithZone();
    }

    void SummonedCreatureJustDied(Creature* summoned) override
    {
        ObjectGuid const guid = summoned->GetObjectGuid();
        if (m_summons.count(guid))
            summoned->ForcedDespawn(2000);
        if (m_balconySummons.erase(guid))
            CheckBalconyCleared();
    }

    void SummonedJustReachedHome(Creature* summoned) override
    {
        if (m_summons.count(summoned->GetObjectGuid()))
            DespawnSummon(summoned);
    }

    void SummonedCreatureDespawn(Creature* summoned) override
    {
        ObjectGuid const guid = summoned->GetObjectGuid();
        m_summons.erase(guid);
        if (m_balconySummons.erase(guid))
            CheckBalconyCleared();
    }

    void EnterEvadeMode() override
    {
        if (IsReturningHome())
            return;

        ResetEncounter();
        BossAI::EnterEvadeMode();
    }

    void JustDied(Unit* killer) override
    {
        m_balconySummons.clear();
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_SKELETONS);
        BossAI::JustDied(killer);
    }

    void DamageTaken(Unit* /*dealer*/, uint32& damage, DamageEffectType /*damageType*/, SpellEntry const* /*spellInfo*/) override
    {
        if (m_phase == PHASE_BALCONY)
            damage = 0;
        else if (m_phase == PHASE_TELEPORTING)
        {
            // A lethal hit during the teleport can leave the encounter door locked.
            if (uint32 const health = m_creature->GetHealth(); health && damage >= health)
                damage = health - 1;
        }
    }

    void OnSpellCast(SpellEntry const* spellInfo, Unit* /*target*/) override
    {
        switch (spellInfo->Id)
        {
            case SPELL_BLINK_1:
            case SPELL_BLINK_2:
            case SPELL_BLINK_3:
            case SPELL_BLINK_4:
                DoResetThreat();
                break;
            default:
                break;
        }
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case NOTH_PHASE_BALCONY:
                StartBalcony();
                break;
            case NOTH_PHASE_GROUND:
                ReturnToGround();
                break;
            case NOTH_SUMMON:
                SummonWave();
                break;
            default:
                break;
        }
    }

private:
    NothPhase m_phase = PHASE_GROUND;
    uint8 m_balcony = 0;
    uint8 m_waves = 0;
    GuidSet m_summons;
    GuidSet m_balconySummons;

    void StartBalcony()
    {
        m_phase = PHASE_TELEPORTING;
        if (DoCastSpellIfCan(nullptr, SPELL_TELEPORT) != CAST_OK)
        {
            m_phase = PHASE_GROUND;
            return;
        }

        m_phase = PHASE_BALCONY;
        m_waves = 0;
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_SKELETONS);
        m_creature->SetSpellList(0);
        m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER);
        SetAIImmobilizedState(true, true);
        SetCombatMovement(false);
        SetMeleeEnabled(false);
        StopTargeting(true);
        m_creature->SetTarget(nullptr);
        DoCastSpellIfCan(nullptr, SPELL_IMMUNE_ALL, CAST_TRIGGERED);

        DisableCombatAction(NOTH_PHASE_BALCONY);
        ResetCombatAction(NOTH_PHASE_GROUND, balconyTimeouts[m_balcony]);
        ResetCombatAction(NOTH_SUMMON, 10s);
    }

    void ReturnToGround()
    {
        if (DoCastSpellIfCan(nullptr, SPELL_TELEPORT_RETURN) != CAST_OK)
            return;

        RestoreGroundState(true);
        m_creature->SetSpellList(m_creature->GetCreatureInfo()->SpellList);
        m_balconySummons.clear();
        DisableCombatAction(NOTH_PHASE_GROUND);
        ResetCombatAction(NOTH_SUMMON, 5s);
        if (m_balcony < std::size(groundDurations))
            ResetCombatAction(NOTH_PHASE_BALCONY, groundDurations[m_balcony]);
        ++m_balcony;
    }

    void RestoreGroundState(bool resumeChase = false)
    {
        m_phase = PHASE_GROUND;
        m_creature->RemoveAurasDueToSpell(SPELL_IMMUNE_ALL);
        m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER);
        SetAIImmobilizedState(false, true);
        SetCombatMovement(true, resumeChase);
        SetMeleeEnabled(true);
        StopTargeting(false);
        HandleTargetRestoration();
    }

    void ResetEncounter()
    {
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_SKELETONS);
        if (m_phase == PHASE_BALCONY && DoCastSpellIfCan(nullptr, SPELL_TELEPORT_RETURN, CAST_TRIGGERED) != CAST_OK)
        {
            float x, y, z, orientation;
            m_creature->GetRespawnCoord(x, y, z, &orientation);
            m_creature->NearTeleportTo(x, y, z, orientation, true);
        }
        RestoreGroundState();
        m_balcony = 0;
        m_waves = 0;
        m_balconySummons.clear();

        GuidSet summons;
        summons.swap(m_summons);
        for (ObjectGuid guid : summons)
            if (Creature* summoned = m_creature->GetMap()->GetCreature(guid))
                DespawnSummon(summoned);
    }

    void DespawnSummon(Creature* summoned)
    {
        if (summoned->IsTemporarySummon() && !summoned->GetMap()->IsInRemoveList(summoned))
            static_cast<TemporarySpawn*>(summoned)->UnSummon();
    }

    void CheckBalconyCleared()
    {
        if (m_phase == PHASE_BALCONY && m_waves == 2 && m_balconySummons.empty())
            ReduceTimer(NOTH_PHASE_GROUND, 100u);
    }

    void SummonWave()
    {
        if (m_phase == PHASE_GROUND)
        {
            if (DoCastSpellIfCan(nullptr, SPELL_SUMMON_SKELETONS) == CAST_OK)
            {
                DoBroadcastText(SAY_SUMMON, m_creature);
                ResetCombatAction(NOTH_SUMMON, 30s);
            }
            return;
        }

        DoSummonPlaguedChampions(m_balcony == 2);
        if (m_balcony > 0)
            DoSummonPlaguedGuardians();

        if (++m_waves == 2)
            DisableCombatAction(NOTH_SUMMON);
        else
            ResetCombatAction(NOTH_SUMMON, balconyWaveIntervals[m_balcony]);
        CheckBalconyCleared();
    }

    void DoSummonPlaguedChampions(bool includeConstructs)
    {
        DoCastSpellIfCan(nullptr, spellSummonPlaguedChampionSWList[urand(0, 1)], CAST_TRIGGERED);
        DoCastSpellIfCan(nullptr, spellSummonPlaguedChampionNWList[urand(0, 1)], CAST_TRIGGERED);
        DoCastSpellIfCan(nullptr, includeConstructs ? SPELL_SUMMON_CONSTR02 : spellSummonPlaguedChampionNEList[urand(0, 1)], CAST_TRIGGERED);
        DoCastSpellIfCan(nullptr, includeConstructs ? SPELL_SUMMON_CONSTR01 : spellSummonPlaguedChampionWestList[urand(0, 3)], CAST_TRIGGERED);
    }

    void DoSummonPlaguedGuardians()
    {
        DoCastSpellIfCan(nullptr, spellSummonPlaguedGuardianNENWList[urand(0, 1)], CAST_TRIGGERED);
        DoCastSpellIfCan(nullptr, spellSummonPlaguedGuardianSWList[urand(0, 1)], CAST_TRIGGERED);
    }
};

// 29208 - 29211
struct BlinkNoth : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* caster = spell->GetCaster();
        if (effIdx == EFFECT_INDEX_0 && caster && caster->GetEntry() == NPC_NOTH && spell->GetUnitTarget() == caster)
            caster->CastSpell(nullptr, SPELL_CRIPPLE, TRIGGERED_OLD_TRIGGERED);
    }
};

// 29252 - Summon Skeletons - Delay for summon after text
struct SummonSkeletonsNoth : public AuraScript
{
    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        data.spellInfo = nullptr; // disable normal triggering
        Unit* noth = aura->GetTarget();
        if (!noth->IsAlive() || !noth->IsInCombat())
            return;

        for (const uint32 spell : { SPELL_SUMMON_WARRIOR_1, SPELL_SUMMON_WARRIOR_2, SPELL_SUMMON_WARRIOR_3 })
            noth->CastSpell(nullptr, spell, TRIGGERED_OLD_TRIGGERED);
    }
};

// 30228 - Despawn Summons
struct DespawnSummonsNoth : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (target && target->IsCreature())
            static_cast<Creature*>(target)->ForcedDespawn();
    }
};

void AddSC_boss_noth()
{
    Script* newScript = new Script;
    newScript->Name = "boss_noth";
    newScript->GetAI = &GetNewAIInstance<boss_nothAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<BlinkNoth>("spell_blink_noth");
    RegisterSpellScript<SummonSkeletonsNoth>("spell_summon_skeletons_noth");
    RegisterSpellScript<DespawnSummonsNoth>("spell_despawn_summons_noth");
}
