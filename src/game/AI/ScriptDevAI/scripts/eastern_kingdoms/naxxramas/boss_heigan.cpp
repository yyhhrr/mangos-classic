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
SDName: Boss_Heigan
SDComment:
SDCategory: Naxxramas
EndScriptData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Entities/TemporarySpawn.h"
#include "naxxramas.h"

enum
{
    PHASE_GROUND            = 1,
    PHASE_PLATFORM          = 2,

    SAY_AGGRO1              = 13041,
    SAY_AGGRO2              = 13042,
    SAY_AGGRO3              = 13043,
    SAY_SLAY                = 13045,
    SAY_TAUNT1              = 13046,
    SAY_TAUNT2              = 13047,
    SAY_TAUNT3              = 13048,
    SAY_TAUNT4              = 13050,
    SAY_CHANNELING          = 13049,
    SAY_DEATH               = 13044,

    // Heigan spells
    SPELL_TELEPORT_SELF     = 30211,
    SPELL_TELEPORT_PLAYERS  = 29273,
    SPELL_PLAGUE_CLOUD      = 29350,                // Heigan's 45-second platform channel
    SPELL_FISSURE_ERUPTION  = 29371,                // Cast by activated floor traps
    SPELL_TUNNEL_ERUPTION   = 30244,                // Normally triggered by 30243 every 3 seconds

    MAX_PLAYERS_TELEPORT    = 3,

    NPC_WORLD_TRIGGER       = 15384
};

static constexpr float MAX_ROOM_X = 2825.0f;
static constexpr float TUNNEL_DOOR_Y = -3737.34f;
static constexpr auto SLOW_ERUPTION_INTERVAL = 10s;
static constexpr auto FAST_ERUPTION_INTERVAL = 3s;

// Eye Stalk spawn locations that cover the tunnel at the eruption's 30-yard radius.
static Position const tunnelWavePositions[] =
{
    {2761.28f, -3765.37f, 275.08f, 1.24f},
    {2797.91f, -3776.86f, 275.08f, 2.25f},
    {2821.16f, -3759.75f, 275.08f, 4.47f},
    {2843.54f, -3768.08f, 275.08f, 3.06f},
    {2867.20f, -3778.21f, 275.08f, 3.01f},
    {2895.25f, -3779.50f, 275.08f, 2.40f},
};

static bool IsInHeiganRoom(WorldObject const& object)
{
    return object.GetPositionX() >= 2723.f && object.GetPositionX() <= MAX_ROOM_X &&
        object.GetPositionY() >= TUNNEL_DOOR_Y && object.GetPositionY() <= -3640.f;
}

static bool IsInEyeStalkTunnel(WorldObject const& object)
{
    return object.GetPositionX() >= 2742.f && object.GetPositionX() <= 2921.f &&
        object.GetPositionY() >= -3800.f && object.GetPositionY() < TUNNEL_DOOR_Y;
}

enum HeiganActions
{
    HEIGAN_TAUNT,
    HEIGAN_ACTION_MAX,
    HEIGAN_DOOR,
};

struct boss_heiganAI : public BossAI
{
    boss_heiganAI(Creature* creature) : BossAI(creature, HEIGAN_ACTION_MAX), m_instance(static_cast<ScriptedInstance*>(creature->GetInstanceData()))
    {
        m_creature->GetCombatManager().SetLeashingCheck([&](Unit*, float x, float /*y*/, float /*z*/)
        {
            float respawnX, respawnY, respawnZ;
            m_creature->GetRespawnCoord(respawnX, respawnY, respawnZ);
            return m_creature->GetDistance2d(respawnX, respawnY) > 90.f || x > MAX_ROOM_X;
        });
        SetDataType(TYPE_HEIGAN);
        AddOnKillText(SAY_SLAY);
        AddOnDeathText(SAY_DEATH);
        AddOnAggroText(SAY_AGGRO1, SAY_AGGRO2, SAY_AGGRO3);
        AddCombatAction(HEIGAN_TAUNT, 25u * IN_MILLISECONDS, 90u * IN_MILLISECONDS);
        AddCustomAction(HEIGAN_DOOR, true, [&]() { CloseEntrance(); });
    }

    void Reset() override
    {
        StopEncounter();
        BossAI::Reset();
        SetCombatMovement(true);
        SetMeleeEnabled(true);
        StopTargeting(false);
    }

    void Aggro(Unit* unit) override
    {
        BossAI::Aggro(unit);
        m_encounterActive = true;
        TimePoint const now = m_creature->GetMap()->GetCurrentClockTime();
        m_phaseEnds = now + 90s;
        m_nextEruption = now + 15s;
        ResetTimer(HEIGAN_DOOR, 15u * IN_MILLISECONDS);
    }

    void JustDied(Unit* killer) override
    {
        StopEncounter();
        BossAI::JustDied(killer);
    }

    void EnterEvadeMode() override
    {
        if (IsReturningHome())
            return;
        StopEncounter();
        BossAI::EnterEvadeMode();
    }

    void UpdateAI(uint32 diff) override
    {
        if (m_encounterActive && m_creature->IsInCombat() && !m_creature->getThreatManager().isThreatListEmpty())
            UpdateEncounter(m_creature->GetMap()->GetCurrentClockTime());
        BossAI::UpdateAI(diff);
    }

    void ExecuteAction(uint32 action) override
    {
        if (action != HEIGAN_TAUNT)
            return;

        static constexpr uint32 taunts[] = { SAY_TAUNT1, SAY_TAUNT2, SAY_TAUNT3, SAY_TAUNT4 };
        DoBroadcastText(taunts[urand(0, 3)], m_creature);
        ResetCombatAction(HEIGAN_TAUNT, urand(25, 90) * IN_MILLISECONDS);
    }

    bool CanTeleportPlayer(Unit const& target) const
    {
        if (!m_encounterActive || m_phase != PHASE_GROUND || !target.IsPlayer() || !target.IsAlive() ||
            &target == m_creature->GetVictim() || !IsInHeiganRoom(target))
            return false;

        ThreatList const& threat = m_creature->getThreatManager().getThreatList();
        auto const highest = std::max_element(threat.begin(), threat.end(),
            [](HostileReference const* left, HostileReference const* right) { return left->getThreat() < right->getThreat(); });
        return highest != threat.end() && (*highest)->getUnitGuid() != target.GetObjectGuid() &&
            std::any_of(threat.begin(), threat.end(),
                [&](HostileReference const* ref) { return ref->getUnitGuid() == target.GetObjectGuid(); });
    }

    bool OwnsTunnelTrigger(WorldObject const& caster) const
    {
        return m_tunnelTriggers.count(caster.GetObjectGuid());
    }

    bool IsCurrentEruption(Spell const& spell) const
    {
        if (!m_eruptionInProgress)
            return false;
        if (spell.m_spellInfo->Id == SPELL_TUNNEL_ERUPTION)
            return OwnsTunnelTrigger(*spell.GetTrueCaster());
        return spell.GetTrueCaster()->IsGameObject() && spell.GetCaster() && spell.GetCaster() == GetRoomTrigger();
    }

    bool HasTakenEruption(ObjectGuid guid) const
    {
        return m_eruptionVictims.count(guid);
    }

    bool RecordEruption(ObjectGuid guid)
    {
        return m_eruptionVictims.insert(guid).second;
    }

private:
    ScriptedInstance* m_instance;
    uint8 m_phase = PHASE_GROUND;
    uint8 m_safeZoneStep = 0;
    bool m_encounterActive = false;
    bool m_eruptionInProgress = false;
    bool m_floorEruptionReady = true;
    TimePoint m_phaseEnds;
    TimePoint m_nextEruption;
    TimePoint m_nextChannelAttempt;
    GuidSet m_tunnelTriggers;
    GuidSet m_eruptionVictims;

    void UpdateEncounter(TimePoint now)
    {
        // The phase boundary always takes priority over a wave due on the same update.
        if (now >= m_phaseEnds)
        {
            if (m_phase == PHASE_PLATFORM)
                StartGroundPhase(now);
            else
                TryStartPlatformPhase(now);
        }

        if (m_phase == PHASE_PLATFORM && m_nextChannelAttempt != TimePoint{} && now >= m_nextChannelAttempt)
        {
            if (DoCastSpellIfCan(nullptr, SPELL_PLAGUE_CLOUD) == CAST_OK)
            {
                DoBroadcastText(SAY_CHANNELING, m_creature);
                m_nextChannelAttempt = TimePoint{};
            }
            else
                m_nextChannelAttempt = now + 250ms;
        }
        if (now >= m_nextEruption)
        {
            Erupt();
            m_nextEruption = now + (m_phase == PHASE_GROUND ? SLOW_ERUPTION_INTERVAL : FAST_ERUPTION_INTERVAL);
        }
    }

    void StartGroundPhase(TimePoint now)
    {
        ClearTunnelTriggers();
        m_nextChannelAttempt = TimePoint{};
        m_creature->InterruptNonMeleeSpells(true);
        m_creature->SetSpellList(m_creature->GetCreatureInfo()->SpellList);
        SetCombatMovement(true, true);
        SetMeleeEnabled(true);
        StopTargeting(false);
        ResetCombatAction(HEIGAN_TAUNT, 5s);

        m_phase = PHASE_GROUND;
        m_safeZoneStep = 0;
        m_floorEruptionReady = true;
        m_phaseEnds = now + 90s;
        m_nextEruption = now + SLOW_ERUPTION_INTERVAL;
    }

    void TryStartPlatformPhase(TimePoint now)
    {
        if (DoCastSpellIfCan(nullptr, SPELL_TELEPORT_SELF) != CAST_OK)
        {
            m_phaseEnds = now + 250ms;
            return;
        }

        m_phase = PHASE_PLATFORM;
        m_safeZoneStep = 0;
        m_floorEruptionReady = false;
        m_phaseEnds = now + 45s;
        m_nextEruption = now + FAST_ERUPTION_INTERVAL;
        m_nextChannelAttempt = now + 100ms;

        DisableCombatAction(HEIGAN_TAUNT);
        m_creature->SetSpellList(0);
        SetCombatMovement(false, true);
        SetMeleeEnabled(false);
        StopTargeting(true);
        for (Position const& anchor : tunnelWavePositions)
            if (Creature* trigger = m_creature->SummonCreature(NPC_HEIGAN_PLAGUE_WAVE,
                anchor.x, anchor.y, anchor.z, anchor.o, TEMPSPAWN_TIMED_DESPAWN, 45000))
                m_tunnelTriggers.insert(trigger->GetObjectGuid());
    }

    Creature* GetRoomTrigger() const
    {
        return m_instance ? m_instance->GetSingleCreatureFromStorage(NPC_HEIGAN_PLAGUE_WAVE, true) : nullptr;
    }

    void Erupt()
    {
        // All fissures and tunnel eruptions in this wave share one set of damaged players.
        static constexpr uint32 waveSpells[] = { 30116, 30117, 30118, 30119, 30118, 30117 };
        m_eruptionVictims.clear();
        m_eruptionInProgress = true;
        if (m_floorEruptionReady)
        {
            if (Creature* trigger = GetRoomTrigger())
                trigger->CastSpell(trigger, waveSpells[m_safeZoneStep], TRIGGERED_OLD_TRIGGERED);
            m_safeZoneStep = (m_safeZoneStep + 1) % std::size(waveSpells);
        }
        // Tunnel poison starts one interval before the first fast floor eruption.
        m_floorEruptionReady = true;
        if (m_phase == PHASE_PLATFORM)
        {
            Map* map = m_creature->GetMap();
            GuidSet const triggers = m_tunnelTriggers;
            for (ObjectGuid guid : triggers)
            {
                if (!m_eruptionInProgress)
                    break;
                if (Creature* trigger = map->GetCreature(guid); trigger && !map->IsInRemoveList(trigger))
                    trigger->CastSpell(trigger, SPELL_TUNNEL_ERUPTION, TRIGGERED_OLD_TRIGGERED);
            }
        }
        m_eruptionInProgress = false;
    }

    void ClearTunnelTriggers()
    {
        Map* map = m_creature->GetMap();
        for (ObjectGuid guid : m_tunnelTriggers)
            if (Creature* trigger = map->GetCreature(guid); trigger && !map->IsInRemoveList(trigger))
                static_cast<TemporarySpawn*>(trigger)->UnSummon();
        m_tunnelTriggers.clear();
    }

    void StopEncounter()
    {
        m_encounterActive = false;
        m_eruptionInProgress = false;
        m_eruptionVictims.clear();
        m_nextChannelAttempt = TimePoint{};
        DisableTimer(HEIGAN_DOOR);
        if (m_phase == PHASE_PLATFORM)
            m_creature->InterruptNonMeleeSpells(true);
        m_phase = PHASE_GROUND;
        m_safeZoneStep = 0;
        ClearTunnelTriggers();
    }

    void CloseEntrance()
    {
        if (!m_encounterActive || !m_instance)
            return;
        if (GameObject* door = m_instance->GetSingleGameObjectFromStorage(GO_PLAG_HEIG_ENTRY_DOOR))
            door->SetGoState(GO_STATE_READY);
    }
};

/*###################
## npc_diseased_maggot
####################*/

struct npc_diseased_maggotAI : public ScriptedAI
{
    npc_diseased_maggotAI(Creature* creature) : ScriptedAI(creature)
    {
        m_instance = (instance_naxxramas*)creature->GetInstanceData();
        Reset();
    }

    instance_naxxramas* m_instance;

    uint32 m_resetCheckTimer;

    void Reset() override
    {
        m_resetCheckTimer = 3 * IN_MILLISECONDS;
    }

    void UpdateAI(const uint32 diff) override
    {
        // Do nothing if no target
        if (!m_creature->SelectHostileTarget() || !m_creature->GetVictim())
            return;

        if (m_resetCheckTimer <= diff)
        {
            // Check if we are in range of the trigger NPC in the middle of Heigan room, if so: force evade
            if (Creature* trigger = GetClosestCreatureWithEntry(m_creature, NPC_WORLD_TRIGGER, 45.0f))
                m_creature->AI()->EnterEvadeMode();
            m_resetCheckTimer = 3 * IN_MILLISECONDS;
        }
        else
            m_resetCheckTimer -= diff;

        DoMeleeAttackIfReady();
    }
};

static boss_heiganAI* GetHeiganAI(WorldObject const& caster)
{
    auto* instance = dynamic_cast<instance_naxxramas*>(caster.GetInstanceData());
    Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_HEIGAN, true) : nullptr;
    return boss ? dynamic_cast<boss_heiganAI*>(boss->AI()) : nullptr;
}

// 29371 and 30244 - Eruption
struct HeiganEruptionDamage : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex /*effIdx*/) const override
    {
        WorldObject const& caster = *spell->GetTrueCaster();
        auto* heigan = GetHeiganAI(caster);
        if (!heigan)
            return true;

        if (spell->m_spellInfo->Id == SPELL_TUNNEL_ERUPTION && heigan->OwnsTunnelTrigger(caster) &&
            !IsInEyeStalkTunnel(*target))
            return false;
        return !target->IsPlayer() || !heigan->IsCurrentEruption(*spell) || !heigan->HasTakenEruption(target->GetObjectGuid());
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (effIdx != EFFECT_INDEX_0 || !target || !target->IsPlayer())
            return;
        if (auto* heigan = GetHeiganAI(*spell->GetTrueCaster()); heigan && heigan->IsCurrentEruption(*spell))
            if (!heigan->RecordEruption(target->GetObjectGuid()))
                spell->SetDamage(0);
    }
};

// 29310 - Mana Burn
struct HeiganManaBurn : public SpellScript
{
    void OnRadiusCalculate(Spell* spell, SpellEffectIndex /*effIdx*/, bool /*targetB*/, float& radius) const override
    {
        Unit const* caster = spell->GetCaster();
        // The outer corners of the raised platform are beyond the normal 25-yard radius.
        if (caster && caster->GetEntry() == NPC_HEIGAN && caster->GetPositionZ() >= 275.9f &&
            caster->IsWithinDist2d(2794.61f, -3707.68f, 28.f))
            radius = std::max(radius, 28.f);
    }
};

// 29499 - Teleport Trigger
struct TeleportTrigger : public SpellScript
{
    void OnInit(Spell* spell) const override
    {
        spell->SetMaxAffectedTargets(MAX_PLAYERS_TELEPORT);
    }

    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* caster = spell->GetCaster();
        auto* heigan = caster ? dynamic_cast<boss_heiganAI*>(caster->AI()) : nullptr;
        return heigan && heigan->CanTeleportPlayer(*target);
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (target)
            target->CastSpell(target, SPELL_TELEPORT_PLAYERS, TRIGGERED_OLD_TRIGGERED);
    }
};

void AddSC_boss_heigan()
{

    Script* newScript = new Script;
    newScript->Name = "boss_heigan";
    newScript->GetAI = &GetNewAIInstance<boss_heiganAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "npc_diseased_maggot";
    newScript->GetAI = &GetNewAIInstance<npc_diseased_maggotAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<HeiganEruptionDamage>("spell_heigan_eruption_damage");
    RegisterSpellScript<HeiganManaBurn>("spell_heigan_mana_burn");
    RegisterSpellScript<TeleportTrigger>("spell_teleport_trigger");
}
