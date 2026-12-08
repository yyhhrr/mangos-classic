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
SDName: Boss_Gluth
SD%Complete: 99
SDComment: The original Decimate trigger condition is unknown.
SDCategory: Naxxramas
EndScriptData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Entities/TemporarySpawn.h"
#include "Maps/GridMap.h"
#include "naxxramas.h"

enum
{
    EMOTE_BOSS_GENERIC_ENRAGED       = 2384,
    EMOTE_SPOTS_ZOMBIE_CHOW         = 12242,
    EMOTE_DEVOURS_NEARBY_ZOMBIES    = 12348,

    SPELL_DOUBLE_ATTACK             = 19818,
    SPELL_MORTAL_WOUND              = 25646,
    SPELL_DECIMATE                  = 28374,
    SPELL_DECIMATE_DAMAGE           = 28375,
    SPELL_FRENZY                    = 28371,
    SPELL_BERSERK                   = 26662,
    SPELL_TERRIFYING_ROAR           = 29685,
    SPELL_SUMMON_ZOMBIE_CHOW_AURA   = 28216,
    SPELL_ZOMBIE_CHOW_SEARCH        = 28235,
    SPELL_ZOMBIE_CHOW_DEVOUR        = 28239,

    WMO_NAXXRAMAS                   = 4489,
    WMO_GLUTH_ROOM                  = 19900,
};

static constexpr char ZombieSpawnPoints[] = "GLUTH_WORLD_TRIGGER_ZOMBIE_CHOW";
static constexpr auto ZombieSpawnInterval = 6s;
static constexpr auto DevourDelay = 1500ms;
static constexpr auto DecimateDevourDelay = 7s;
static constexpr auto BerserkDelay = 15s;
static constexpr float DevourDistance = 10.0f;

enum GluthActions
{
    GLUTH_MORTAL_WOUND,
    GLUTH_FRENZY,
    GLUTH_ROAR,
    GLUTH_DECIMATE,
    GLUTH_BERSERK,
    GLUTH_DEVOUR_CHOW,
    GLUTH_DEVOUR_DECIMATED_CHOW,
    GLUTH_ACTION_MAX,

    GLUTH_SUMMON_CHOW,
};

struct boss_gluthAI : public BossAI
{
    boss_gluthAI(Creature* creature) : BossAI(creature, GLUTH_ACTION_MAX),
        m_instance(creature->GetInstanceData())
    {
        SetDataType(TYPE_GLUTH);
        AddCombatAction(GLUTH_MORTAL_WOUND, 10s);
        AddCombatAction(GLUTH_FRENZY, 10s);
        AddCombatAction(GLUTH_ROAR, 20s);
        AddCombatAction(GLUTH_DECIMATE, true);
        AddCombatAction(GLUTH_BERSERK, true);
        AddCombatAction(GLUTH_DEVOUR_CHOW, true);
        AddCombatAction(GLUTH_DEVOUR_DECIMATED_CHOW, true);
        AddCustomAction(GLUTH_SUMMON_CHOW, true, [this]()
        {
            if (!IsEncounterActive())
                return;

            SummonZombie();
            ResetTimer(GLUTH_SUMMON_CHOW, ZombieSpawnInterval);
        }, TIMER_COMBAT_COMBAT);
    }

    void Reset() override
    {
        StopEncounter();
        BossAI::Reset();
        // The AI owns these abilities even when the world still has the old spell list.
        m_creature->SetSpellList(0);
    }

    void Aggro(Unit* who) override
    {
        BossAI::Aggro(who);
        if (!IsEncounterActive())
            return;

        DoCastSpellIfCan(nullptr, SPELL_ZOMBIE_CHOW_SEARCH, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
        DoCastSpellIfCan(nullptr, SPELL_DOUBLE_ATTACK, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
        ResetTimer(GLUTH_SUMMON_CHOW, ZombieSpawnInterval);
        // Classic Era does not use a fixed timer. Retain the legacy cadence until the trigger is known.
        ResetCombatAction(GLUTH_DECIMATE, 105s);
    }

    void EnterEvadeMode() override
    {
        StopEncounter();
        BossAI::EnterEvadeMode();
    }

    void JustDied(Unit* killer) override
    {
        StopEncounter();
        BossAI::JustDied(killer);
    }

    void JustSummoned(Creature* summon) override
    {
        if (summon->GetEntry() != NPC_ZOMBIE_CHOW || !summon->IsTemporarySummon() ||
            summon->GetSpawnerGuid() != m_creature->GetObjectGuid())
            return;

        if (!IsEncounterActive())
        {
            static_cast<TemporarySpawn*>(summon)->UnSummon();
            return;
        }

        m_zombies.insert(summon->GetObjectGuid());
        summon->SetInCombatWithZone();
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        ObjectGuid const guid = summon->GetObjectGuid();
        m_zombies.erase(guid);
        m_decimatedZombies.erase(guid);
    }

    void UpdateAI(uint32 diff) override
    {
        BossAI::UpdateAI(diff);
        if (!IsEncounterActive())
            return;

        // Fear or a stun can prevent starting a follow at the moment Decimate hits.
        for (ObjectGuid guid : m_decimatedZombies)
        {
            Creature* zombie = m_creature->GetMap()->GetCreature(guid);
            if (zombie && zombie->IsAlive() && !zombie->hasUnitState(UNIT_STAT_LOST_CONTROL) &&
                zombie->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
                zombie->GetMotionMaster()->MoveFollow(m_creature, CONTACT_DISTANCE, 0.0f);
        }
    }

    void ExecuteAction(uint32 action) override
    {
        if (!IsEncounterActive())
            return;

        switch (action)
        {
            case GLUTH_MORTAL_WOUND:
                if (DoCastSpellIfCan(m_creature->GetVictim(), SPELL_MORTAL_WOUND) == CAST_OK)
                    ResetCombatAction(action, 10s);
                break;
            case GLUTH_FRENZY:
                if (DoCastSpellIfCan(nullptr, SPELL_FRENZY) == CAST_OK)
                {
                    DoBroadcastText(EMOTE_BOSS_GENERIC_ENRAGED, m_creature);
                    ResetCombatAction(action, RandomTimer(10s, 12s));
                }
                break;
            case GLUTH_ROAR:
                if (DoCastSpellIfCan(nullptr, SPELL_TERRIFYING_ROAR) == CAST_OK)
                    ResetCombatAction(action, 20s);
                break;
            case GLUTH_DECIMATE:
                if (DoCastSpellIfCan(nullptr, SPELL_DECIMATE) != CAST_OK)
                    ResetCombatAction(action, 1s);
                break;
            case GLUTH_BERSERK:
                if (DoCastSpellIfCan(nullptr, SPELL_BERSERK) == CAST_OK)
                    DisableCombatAction(action);
                break;
            case GLUTH_DEVOUR_CHOW:
            {
                Creature* zombie = m_creature->GetMap()->GetCreature(m_devourTarget);
                m_devourTarget = ObjectGuid();
                DisableCombatAction(action);
                if (zombie)
                    DevourZombie(*zombie);
                break;
            }
            case GLUTH_DEVOUR_DECIMATED_CHOW:
            {
                DisableCombatAction(action);
                bool devoured = false;
                GuidSet const targets = m_decimatedZombies;
                for (ObjectGuid guid : targets)
                    if (Creature* zombie = m_creature->GetMap()->GetCreature(guid); zombie && DevourZombie(*zombie))
                        devoured = true;

                if (devoured)
                    DoBroadcastText(EMOTE_DEVOURS_NEARBY_ZOMBIES, m_creature);
                break;
            }
        }
    }

    bool CanDecimate(Unit& target) const
    {
        if (!IsEncounterActive() || !target.IsAlive())
            return false;

        if (IsEncounterZombie(target))
            return true;

        if (!target.IsPlayer() || !m_creature->getThreatManager().HasThreat(&target, true))
            return false;

        auto const& home = m_creature->GetRespawnPosition();
        if (std::abs(target.GetPositionZ() - home.z) > 12.0f)
            return false;

        uint32 flags;
        int32 adt, root, group;
        float const x = target.GetPositionX();
        float const y = target.GetPositionY();
        if (target.GetMap()->GetTerrain()->GetAreaInfo(x, y, target.GetPositionZ(), flags, adt, root, group))
            return root == WMO_NAXXRAMAS && group == WMO_GLUTH_ROOM;

        // Approximate the room footprint when WMO area data are unavailable.
        return x >= 3231.0f && x <= 3354.0f && y >= -3210.0f && y <= -3087.0f &&
            x + y < 238.5f;
    }

    void HandleDecimateHit(Unit& target)
    {
        if (!IsEncounterActive() || !target.IsAlive() || !m_zombies.count(target.GetObjectGuid()))
            return;

        if (m_decimatedZombies.insert(target.GetObjectGuid()).second)
        {
            target.AI()->SetReactState(REACT_PASSIVE);
            target.AI()->SetCombatScriptStatus(true);
            target.AttackStop();
            target.SetTarget(nullptr);
            target.getThreatManager().modifyAllThreatPercent(-100);
        }
    }

    void HandleDecimateFinish()
    {
        if (!IsEncounterActive())
            return;

        ResetCombatAction(GLUTH_DECIMATE, RandomTimer(100s, 110s));
        ResetCombatAction(GLUTH_DEVOUR_DECIMATED_CHOW, DecimateDevourDelay);
        if (++m_decimateCount == 3)
            ResetCombatAction(GLUTH_BERSERK, BerserkDelay);
    }

    bool IsDevourSearchTarget(Unit const& target) const
    {
        return IsEncounterActive() && IsEncounterZombie(target) && m_creature->IsWithinLOSInMap(&target);
    }

    void QueueDevour(Unit& target)
    {
        if (m_devourTarget || !IsDevourSearchTarget(target))
            return;

        m_devourTarget = target.GetObjectGuid();
        DoBroadcastText(EMOTE_SPOTS_ZOMBIE_CHOW, m_creature, &target);
        ResetCombatAction(GLUTH_DEVOUR_CHOW, DevourDelay);
    }

private:
    bool IsEncounterActive() const
    {
        return m_instance && m_instance->GetData(TYPE_GLUTH) == IN_PROGRESS &&
            m_creature->IsInCombat() && m_creature->IsAlive();
    }

    bool IsEncounterZombie(Unit const& target) const
    {
        return target.IsAlive() && m_zombies.count(target.GetObjectGuid());
    }

    bool DevourZombie(Creature& zombie)
    {
        if (!IsDevourSearchTarget(zombie) || !m_creature->IsWithinDistInMap(&zombie, DevourDistance))
            return false;

        if (m_creature->CastSpell(&zombie, SPELL_ZOMBIE_CHOW_DEVOUR, TRIGGERED_OLD_TRIGGERED) != SPELL_CAST_OK ||
            zombie.IsAlive())
            return false;

        m_creature->ModifyHealth(m_creature->GetMaxHealth() / 20);
        return true;
    }

    void SummonZombie()
    {
        auto const* triggers = m_creature->GetMap()->GetCreatures(ZombieSpawnPoints);
        if (!triggers)
            return;

        std::vector<Creature*> vents;
        for (Creature* trigger : *triggers)
            if (trigger && trigger->IsInWorld() && trigger->IsAlive())
                vents.push_back(trigger);

        if (vents.empty())
            return;

        Creature* vent = vents[urand(0, static_cast<uint32>(vents.size() - 1))];
        m_creature->SummonCreature(NPC_ZOMBIE_CHOW, vent->GetPositionX(), vent->GetPositionY(),
            vent->GetPositionZ(), vent->GetOrientation(), TEMPSPAWN_CORPSE_TIMED_DESPAWN, 2 * IN_MILLISECONDS, false, true);
    }

    void StopEncounter()
    {
        DisableCombatAction(GLUTH_DECIMATE);
        DisableCombatAction(GLUTH_BERSERK);
        DisableTimer(GLUTH_SUMMON_CHOW);
        DisableCombatAction(GLUTH_DEVOUR_CHOW);
        DisableCombatAction(GLUTH_DEVOUR_DECIMATED_CHOW);
        m_devourTarget = ObjectGuid();
        m_decimateCount = 0;

        m_creature->RemoveAurasDueToSpell(SPELL_ZOMBIE_CHOW_SEARCH);
        if (auto const* triggers = m_creature->GetMap()->GetCreatures(ZombieSpawnPoints))
            for (Creature* trigger : *triggers)
                trigger->RemoveAurasDueToSpell(SPELL_SUMMON_ZOMBIE_CHOW_AURA);

        m_decimatedZombies.clear();
        GuidSet zombies;
        zombies.swap(m_zombies);
        for (ObjectGuid guid : zombies)
            if (Creature* zombie = m_creature->GetMap()->GetCreature(guid); zombie && !zombie->GetMap()->IsInRemoveList(zombie))
                static_cast<TemporarySpawn*>(zombie)->UnSummon();
    }

    InstanceData* const m_instance;
    GuidSet m_zombies;
    GuidSet m_decimatedZombies;
    ObjectGuid m_devourTarget;
    uint32 m_decimateCount = 0;
};

// 28374 - Decimate
struct Decimate : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex effIdx) const override
    {
        if (effIdx != EFFECT_INDEX_0)
            return true;

        auto* ai = dynamic_cast<boss_gluthAI*>(spell->GetCaster()->AI());
        return ai && ai->CanDecimate(*target);
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (effIdx != EFFECT_INDEX_0 || !target || !target->IsAlive())
            return;

        auto* ai = dynamic_cast<boss_gluthAI*>(spell->GetCaster()->AI());
        if (!ai || !ai->CanDecimate(*target))
            return;

        uint32 const remainingHealth = std::max(1u, target->GetMaxHealth() / 20);
        if (uint32 const health = target->GetHealth(); health > remainingHealth)
        {
            int32 damage = health - remainingHealth;
            spell->GetCaster()->CastCustomSpell(target, SPELL_DECIMATE_DAMAGE, &damage, nullptr, nullptr, TRIGGERED_INSTANT_CAST);
        }

        ai->HandleDecimateHit(*target);
    }

    void OnSuccessfulFinish(Spell* spell) const override
    {
        if (auto* ai = dynamic_cast<boss_gluthAI*>(spell->GetCaster()->AI()))
            ai->HandleDecimateFinish();
    }
};

// 28236 - Zombie Chow Search
struct ZombieChowSearch : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex /*effIdx*/) const override
    {
        auto* ai = dynamic_cast<boss_gluthAI*>(spell->GetCaster()->AI());
        return ai && ai->IsDevourSearchTarget(*target);
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (effIdx == EFFECT_INDEX_0 && target)
            if (auto* ai = dynamic_cast<boss_gluthAI*>(spell->GetCaster()->AI()))
                ai->QueueDevour(*target);
    }
};

void AddSC_boss_gluth()
{
    Script* newScript = new Script;
    newScript->Name = "boss_gluth";
    newScript->GetAI = &GetNewAIInstance<boss_gluthAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<Decimate>("spell_gluth_decimate");
    RegisterSpellScript<ZombieChowSearch>("spell_gluth_zombie_search");
}
