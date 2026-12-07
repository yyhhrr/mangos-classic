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
SDName: Boss_Ouro
SD%Complete: 90
SDComment: Some minor adjustments may be required
SDCategory: Temple of Ahn'Qiraj
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "temple_of_ahnqiraj.h"
#include "AI/ScriptDevAI/base/CombatAI.h"
#include "Spells/Scripts/SpellScript.h"
#include "Spells/SpellMgr.h"

enum
{
    SPELL_DOUBLE_ATTACK      = 18941,
    SPELL_SWEEP              = 26103,
    SPELL_SANDBLAST          = 26102,
    SPELL_BOULDER            = 26616,
    SPELL_BERSERK            = 26615,
    SPELL_BIRTH_SPAWN        = 26586,
    SPELL_GROUND_RUPTURE     = 26100,
    SPELL_SUMMON_BASE        = 26133,
    SPELL_SUBMERGE_VISUAL    = 26063,
    SPELL_SUMMON_OURO_MOUNDS = 26058,
    SPELL_SUMMON_SCARABS     = 26060,
    SPELL_DIRTMOUND_PASSIVE  = 26092,
    SPELL_SCARABS_PERIODIC   = 26619,
};

namespace
{
constexpr float GROUND_RUPTURE_RANGE = 10.0f;
constexpr uint32 OURO_NO_MELEE_SECONDS = 10;

std::vector<Player*> GetOuroPlayers(Creature& creature, instance_temple_of_ahnqiraj const& instance)
{
    std::vector<Player*> players;
    for (auto const& reference : creature.GetMap()->GetPlayers())
        if (Player* player = reference.getSource(); player && instance.IsOuroParticipant(*player))
            players.push_back(player);
    return players;
}
}

enum OuroActions
{
    OURO_ENRAGE,
    OURO_SUBMERGE,
    OURO_BOULDER,
    OURO_SAND_BLAST,
    OURO_SWEEP,
    OURO_DOUBLE_ATTACK,
    OURO_CHECK_MELEE,
    OURO_ACTION_MAX,
    OURO_EMERGE,
    OURO_ENABLE_ATTACK,
    OURO_HIDE,
    OURO_RESTORE_FACING,
};

enum class OuroPhase
{
    Emerging,
    AboveGround,
    Submerged,
};

struct boss_ouroAI : public CombatAI
{
    boss_ouroAI(Creature* creature) : CombatAI(creature, OURO_ACTION_MAX),
        m_instance(static_cast<instance_temple_of_ahnqiraj*>(creature->GetInstanceData()))
    {
        AddTimerlessCombatAction(OURO_ENRAGE, true);
        AddCombatAction(OURO_SUBMERGE, 90000u);
        AddCombatAction(OURO_BOULDER, true);
        AddCombatAction(OURO_SAND_BLAST, 25000u);
        AddCombatAction(OURO_SWEEP, 20000u);
        AddCombatAction(OURO_DOUBLE_ATTACK, 1000, 10000);
        AddCombatAction(OURO_CHECK_MELEE, 1000u);
        AddCustomAction(OURO_EMERGE, true, [&]() { Emerge(); });
        AddCustomAction(OURO_ENABLE_ATTACK, true, [&]() { EnableAttack(); });
        AddCustomAction(OURO_HIDE, true, [&]() { m_creature->SetVisibility(VISIBILITY_OFF); });
        AddCustomAction(OURO_RESTORE_FACING, true, [&]() { RestoreFacing(); });
    }

    instance_temple_of_ahnqiraj* m_instance;
    Position m_home;
    GuidVector m_submergeMounds;
    OuroPhase m_phase = OuroPhase::Emerging;
    ObjectGuid m_sandBlastTarget;
    uint32 m_noMeleeSeconds = 0;
    bool m_enraged = false;

    void Reset() override
    {
        CombatAI::Reset();
        SetCombatMovement(false);
        SetMeleeEnabled(false);
        SetCombatScriptStatus(true);
        m_creature->SetImmobilizedState(true);
        m_phase = OuroPhase::Emerging;
        m_enraged = false;
        m_noMeleeSeconds = 0;
        m_sandBlastTarget.Clear();
        m_submergeMounds.clear();
    }

    void JustRespawned() override
    {
        CombatAI::JustRespawned();
        m_home = m_creature->GetPosition();
        EngagePlayers();
        ResetTimer(OURO_EMERGE, 300);
    }

    void EngagePlayers()
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != IN_PROGRESS)
            return;

        for (Player* player : GetOuroPlayers(*m_creature, *m_instance))
            m_creature->EngageInCombatWith(player);
    }

    void EnterEvadeMode() override
    {
        // The instance decides whether the entire encounter has lost its players.
        if (m_phase == OuroPhase::AboveGround)
            EngagePlayers();
    }

    void UpdateAI(uint32 diff) override
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != IN_PROGRESS)
            return;

        UpdateTimers(diff, m_creature->IsInCombat());
        if (m_phase != OuroPhase::AboveGround)
            return;

        bool const hasVictim = m_creature->SelectHostileTarget();
        UpdateEventTimers(diff);
        // With no melee victim, the rooted boss still has to process its ranged abilities.
        ExecuteActions();
        if (hasVictim)
        {
            UpdateSpellLists();
            DoMeleeAttackIfReady();
        }
    }

    void DamageTaken(Unit* /*dealer*/, uint32& damage, DamageEffectType /*type*/, SpellEntry const* /*spell*/) override
    {
        if (m_phase == OuroPhase::Submerged)
            damage = 0;
    }

    void JustSummoned(Creature* summoned) override
    {
        if (summoned->GetEntry() != NPC_OURO_DIRT_MOUND)
            return;

        if (m_phase == OuroPhase::Submerged)
            m_submergeMounds.push_back(summoned->GetObjectGuid());
        else if (m_enraged)
            summoned->CastSpell(nullptr, SPELL_SCARABS_PERIODIC, TRIGGERED_OLD_TRIGGERED);
    }

    bool IsTargetingRestricted() override
    {
        return bool(m_sandBlastTarget) || CombatAI::IsTargetingRestricted();
    }

    void SpellHitTarget(Unit* target, SpellEntry const* spell, SpellMissInfo miss) override
    {
        if (spell->Id == SPELL_SANDBLAST && miss == SPELL_MISS_NONE)
            m_creature->getThreatManager().modifyThreatPercent(target, -100);
    }

    void RestoreFacing()
    {
        m_sandBlastTarget.Clear();
        if (m_phase == OuroPhase::AboveGround)
            if (Unit* victim = m_creature->GetVictim())
            {
                m_creature->SetTarget(victim);
                m_creature->SetInFront(victim);
            }
    }

    void Burrow()
    {
        if (m_enraged || m_creature->GetHealthPercent() <= 20.0f ||
            DoCastSpellIfCan(nullptr, SPELL_SUBMERGE_VISUAL) != CAST_OK)
            return;

        m_phase = OuroPhase::Submerged;
        SetCombatScriptStatus(true);
        SetMeleeEnabled(false);
        m_creature->AttackStop();
        m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_SPAWNING);
        m_creature->getThreatManager().modifyAllThreatPercent(-100, true);
        m_creature->CastSpell(nullptr, SPELL_SUMMON_OURO_MOUNDS, TRIGGERED_OLD_TRIGGERED);
        m_instance->RemoveOuroBase();
        ResetTimer(OURO_HIDE, 2000);
        ResetTimer(OURO_EMERGE, 30000);
    }

    void Emerge()
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != IN_PROGRESS)
            return;

        auto players = GetOuroPlayers(*m_creature, *m_instance);
        if (players.empty())
        {
            m_instance->SetData(TYPE_OURO, FAIL);
            return;
        }

        if (m_phase == OuroPhase::Submerged)
        {
            // One live mound in the room brings Ouro back. The other mounds erupt into scarabs.
            Creature* carrier = nullptr;
            Position destination = m_home;
            for (ObjectGuid guid : m_submergeMounds)
                if (Creature* mound = m_creature->GetMap()->GetCreature(guid);
                    mound && mound->IsAlive() && m_instance->IsInsideOuroRoom(*mound))
                {
                    carrier = mound;
                    destination = mound->GetPosition();
                    break;
                }

            for (ObjectGuid guid : m_submergeMounds)
            {
                if (Creature* mound = m_creature->GetMap()->GetCreature(guid); mound && mound->IsAlive())
                {
                    if (mound != carrier && m_instance->IsInsideOuroRoom(*mound))
                        mound->CastSpell(nullptr, SPELL_SUMMON_SCARABS, TRIGGERED_OLD_TRIGGERED);
                    mound->ForcedDespawn();
                }
            }
            m_submergeMounds.clear();
            m_creature->NearTeleportTo(destination.x, destination.y, destination.z, destination.o);
        }

        m_phase = OuroPhase::Emerging;
        m_creature->RemoveAurasDueToSpell(SPELL_SUBMERGE_VISUAL);
        m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_SPAWNING);
        m_creature->SetVisibility(VISIBILITY_ON);
        m_creature->CastSpell(nullptr, SPELL_SUMMON_BASE, TRIGGERED_OLD_TRIGGERED);
        m_creature->CastSpell(nullptr, SPELL_BIRTH_SPAWN, TRIGGERED_OLD_TRIGGERED);
        if (GameObject* base = m_instance->GetSingleGameObjectFromStorage(GO_SANDWORM_BASE, true))
            base->SendGameObjectCustomAnim(base->GetObjectGuid());

        for (Player* player : players)
            if (m_creature->GetDistance(player, true, DIST_CALC_NONE) <= GROUND_RUPTURE_RANGE * GROUND_RUPTURE_RANGE)
                m_creature->CastSpell(player, SPELL_GROUND_RUPTURE, TRIGGERED_OLD_TRIGGERED);

        EngagePlayers();
        m_noMeleeSeconds = 0;
        ResetCombatAction(OURO_SUBMERGE, 90000);
        ResetCombatAction(OURO_SAND_BLAST, 25000);
        ResetCombatAction(OURO_SWEEP, 20000);
        ResetCombatAction(OURO_DOUBLE_ATTACK, urand(1000, 10000));
        ResetCombatAction(OURO_CHECK_MELEE, 1000);
        ResetTimer(OURO_ENABLE_ATTACK, 4000);
    }

    void EnableAttack()
    {
        m_phase = OuroPhase::AboveGround;
        SetMeleeEnabled(true);
        SetCombatScriptStatus(false);
    }

    bool HasPlayerInMelee() const
    {
        for (Player const* player : GetOuroPlayers(*m_creature, *m_instance))
            if (m_creature->CanReachWithMeleeAttack(player))
                return true;
        return false;
    }

    std::vector<Player*> GetRangedTargets(uint32 spellId) const
    {
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
        if (!spell)
            return {};

        float const range = GetSpellMaxRange(sSpellRangeStore.LookupEntry(spell->rangeIndex));
        auto players = GetOuroPlayers(*m_creature, *m_instance);
        players.erase(std::remove_if(players.begin(), players.end(), [&](Player const* player)
        {
            return !m_creature->CanAttackSpell(player, spell) || !m_creature->IsWithinLOSInMap(player) ||
                m_creature->GetDistance(player, true, DIST_CALC_COMBAT_REACH) > range;
        }), players.end());
        return players;
    }

    Player* GetSandBlastTarget() const
    {
        Player* target = nullptr;
        float highestThreat = -1.0f;
        for (Player* player : GetRangedTargets(SPELL_SANDBLAST))
        {
            float const threat = m_creature->getThreatManager().getThreat(player, true);
            if (threat > highestThreat)
            {
                highestThreat = threat;
                target = player;
            }
        }
        return target;
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case OURO_ENRAGE:
                if (m_creature->GetHealthPercent() <= 20.0f &&
                    DoCastSpellIfCan(nullptr, SPELL_BERSERK, CAST_TRIGGERED) == CAST_OK)
                {
                    m_enraged = true;
                    DisableCombatAction(OURO_SUBMERGE);
                    DisableCombatAction(OURO_CHECK_MELEE);
                    ResetCombatAction(OURO_BOULDER, 500);
                    SetActionReadyStatus(action, false);
                }
                break;
            case OURO_SUBMERGE:
                Burrow();
                break;
            case OURO_SAND_BLAST:
                if (Player* target = GetSandBlastTarget())
                {
                    m_sandBlastTarget = target->GetObjectGuid();
                    m_creature->SetInFront(target);
                    if (DoCastSpellIfCan(target, SPELL_SANDBLAST) == CAST_OK)
                    {
                        m_creature->SetTarget(target);
                        ResetTimer(OURO_RESTORE_FACING, 2100);
                        ResetCombatAction(action, 25000);
                    }
                    else
                        RestoreFacing();
                }
                break;
            case OURO_SWEEP:
                if (DoCastSpellIfCan(nullptr, SPELL_SWEEP) == CAST_OK)
                    ResetCombatAction(action, 20000);
                break;
            case OURO_DOUBLE_ATTACK:
                if (DoCastSpellIfCan(nullptr, SPELL_DOUBLE_ATTACK) == CAST_OK)
                    ResetCombatAction(action, urand(7000, 13000));
                break;
            case OURO_BOULDER:
            {
                uint32 timer = 500;
                if (!HasPlayerInMelee())
                {
                    auto players = GetRangedTargets(SPELL_BOULDER);
                    if (!players.empty() && DoCastSpellIfCan(players[urand(0, players.size() - 1)], SPELL_BOULDER) == CAST_OK)
                        timer = 2500;
                }
                ResetCombatAction(action, timer);
                break;
            }
            case OURO_CHECK_MELEE:
                if (HasPlayerInMelee())
                    m_noMeleeSeconds = 0;
                else if (++m_noMeleeSeconds >= OURO_NO_MELEE_SECONDS)
                    Burrow();
                ResetCombatAction(action, 1000);
                break;
        }
    }
};

struct npc_ouro_spawnerAI : public Scripted_NoMovementAI
{
    npc_ouro_spawnerAI(Creature* creature) : Scripted_NoMovementAI(creature),
        m_instance(static_cast<instance_temple_of_ahnqiraj*>(creature->GetInstanceData()))
    {
        Reset();
    }

    instance_temple_of_ahnqiraj* m_instance;
    uint32 m_approachTimer = 500;

    void Reset() override
    {
        m_approachTimer = 500;
        DoCastSpellIfCan(nullptr, SPELL_DIRTMOUND_PASSIVE, CAST_AURA_NOT_PRESENT | CAST_TRIGGERED);
    }

    void StartEncounter()
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != NOT_STARTED)
            return;

        m_instance->SetData(TYPE_OURO, IN_PROGRESS);
        Position const home = m_creature->GetPosition();
        if (m_creature->SummonCreature(NPC_OURO, home.x, home.y, home.z, home.o, TEMPSPAWN_DEAD_DESPAWN, 0, true))
            m_creature->ForcedDespawn();
        else
            m_instance->SetData(TYPE_OURO, FAIL);
    }

    void Aggro(Unit* /*who*/) override { StartEncounter(); }

    void UpdateAI(uint32 diff) override
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != NOT_STARTED)
            return;

        if (m_approachTimer > diff)
        {
            m_approachTimer -= diff;
            return;
        }
        m_approachTimer = 500;

        // Loading a restored spawner may not produce a new aggro notification for players already nearby.
        for (Player* player : GetOuroPlayers(*m_creature, *m_instance))
        {
            float const distance = m_creature->GetAttackDistance(player);
            if (distance > 0.0f && m_creature->IsWithinDistInMap(player, distance) && m_creature->IsWithinLOSInMap(player))
            {
                StartEncounter();
                return;
            }
        }
    }
};

struct npc_ouro_moundAI : public ScriptedAI
{
    npc_ouro_moundAI(Creature* creature) : ScriptedAI(creature, 0),
        m_instance(static_cast<instance_temple_of_ahnqiraj*>(creature->GetInstanceData()))
    {
        SetReactState(REACT_DEFENSIVE);
        AddCustomAction(0, 1000u, [&]() { PickNewTarget(); });
    }

    instance_temple_of_ahnqiraj* m_instance;

    void Reset() override
    {
        DoCastSpellIfCan(nullptr, SPELL_DIRTMOUND_PASSIVE, CAST_AURA_NOT_PRESENT | CAST_TRIGGERED);
    }

    void PickNewTarget()
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != IN_PROGRESS)
            return;

        auto players = GetOuroPlayers(*m_creature, *m_instance);
        if (!players.empty())
        {
            Player* target = players[urand(0, players.size() - 1)];
            m_creature->getThreatManager().modifyAllThreatPercent(-100, true);
            m_creature->AddThreat(target, 1000000.f);
            AttackStart(target);
        }
        ResetTimer(0, urand(5000, 10000));
    }
};

struct OuroScarab : public CombatAI
{
    OuroScarab(Creature* creature) : CombatAI(creature, 0),
        m_instance(static_cast<instance_temple_of_ahnqiraj*>(creature->GetInstanceData()))
    {
        SetReactState(REACT_PASSIVE);
        AddCustomAction(0, 4000u, [&]() { UpdateFixate(); });
    }

    instance_temple_of_ahnqiraj* m_instance;
    ObjectGuid m_target;

    void JustRespawned() override
    {
        CombatAI::JustRespawned();
        m_creature->SetCorpseDelay(5);
    }

    void UpdateFixate()
    {
        if (!m_instance || m_instance->GetData(TYPE_OURO) != IN_PROGRESS)
            return;

        Player* target = m_creature->GetMap()->GetPlayer(m_target);
        if (!target || !m_instance->IsOuroParticipant(*target))
        {
            m_creature->FixateTarget(nullptr);
            m_target.Clear();
            auto players = GetOuroPlayers(*m_creature, *m_instance);
            if (!players.empty())
            {
                target = players[urand(0, players.size() - 1)];
                m_target = target->GetObjectGuid();
                SetReactState(REACT_AGGRESSIVE);
                AttackStart(target);
                m_creature->FixateTarget(target);
            }
        }
        ResetTimer(0, 1000);
    }

    void ExecuteAction(uint32 /*action*/) override {}
};

struct PeriodicScarabTrigger : public AuraScript
{
    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        if (!aura->GetTarget()->IsCreature() || aura->GetTarget()->GetEntry() != NPC_OURO_DIRT_MOUND)
            return;

        auto* mound = static_cast<Creature*>(aura->GetTarget());
        if (auto* instance = dynamic_cast<instance_temple_of_ahnqiraj*>(mound->GetInstanceData());
            instance && instance->GetData(TYPE_OURO) == IN_PROGRESS)
        {
            data.spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(SPELL_SUMMON_SCARABS);
            data.caster = mound;
            data.target = nullptr;
            mound->ForcedDespawn(1);
        }
    }
};

void AddSC_boss_ouro()
{
    Script* script = new Script;
    script->Name = "boss_ouro";
    script->GetAI = &GetNewAIInstance<boss_ouroAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "npc_ouro_spawner";
    script->GetAI = &GetNewAIInstance<npc_ouro_spawnerAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "npc_ouro_mound";
    script->GetAI = &GetNewAIInstance<npc_ouro_moundAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "npc_ouro_scarab";
    script->GetAI = &GetNewAIInstance<OuroScarab>;
    script->RegisterSelf();

    RegisterSpellScript<PeriodicScarabTrigger>("spell_periodic_scarab_trigger");
}
