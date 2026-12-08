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

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Entities/TemporarySpawn.h"
#include "naxxramas.h"

namespace
{
enum
{
    SAY_SUMMON_MINIONS = 12999,
    SAY_AGGRO1 = 12995,
    SAY_AGGRO3 = 12997,
    SAY_SLAY1 = 13021,
    SAY_SLAY2 = 13022,
    SAY_DEATH = 13019,
    SAY_CHAIN1 = 13017,
    SAY_CHAIN2 = 13018,
    SAY_FROST_BLAST = 13020,
    SAY_REQUEST_AID = 12998,
    SAY_ANSWER_REQUEST = 12994,

    NPC_ALCOVE_TRIGGER = 15384,
    NPC_SHADOW_FISSURE = 16129,
    NPC_GUARDIAN_TRIGGER = 17286,
    SPELL_VOID_BLAST = 27812,
    SPELL_MANA_EXPLOSION = 27820,
    SPELL_FROSTBOLT = 28478,
    SPELL_BLOOD_TAP = 28470,
    SPELL_FROST_BLAST_DAMAGE = 29879,
    POINT_MARCH_TO_CENTER = 1,
};

constexpr float RoomX = 3716.38f;
constexpr float RoomY = -5106.78f;
constexpr float RoomZ = 141.29f;
constexpr uint32 StopWavesAt = 310000;
constexpr uint32 ActivateAt = 325000;
constexpr uint32 GuardianLimit = 5;
constexpr uint32 ShackleSpells[] = {9484, 9485, 10955};

enum class KelThuzadPhase
{
    Idle,
    Waves,
    Transition,
    Combat,
    Guardians,
};

struct WaveBand
{
    uint32 firstAt;
    uint32 interval;
    uint32 count;
};

struct Reinforcement
{
    uint32 entry;
    uint32 openingAt;
    uint32 openingCount;
    std::array<WaveBand, 5> bands;
};

// Times are relative to the pull. The opening packs are independent of the 120/14/14 reinforcements.
constexpr Reinforcement Reinforcements[] =
{
    {NPC_SOLDIER_FROZEN, 4000, 9, {{{12000, 5000, 13}, {77000, 4000, 15}, {137000, 3000, 18}, {191000, 2000, 27}, {245000, 1000, 47}}}},
    {NPC_UNSTOPPABLE_ABOM, 9000, 3, {{{45000, 30000, 2}, {101000, 25000, 2}, {147000, 20000, 5}, {243000, 15000, 3}, {284000, 10000, 2}}}},
    {NPC_SOUL_WEAVER, 12000, 1, {{{41000, 40000, 1}, {62000, 20000, 1}, {93000, 30000, 3}, {169000, 15000, 9}, {0, 0, 0}}}},
};

struct WaveProgress
{
    uint32 band = 0;
    uint32 sentInBand = 0;
    bool openingSpawned = false;
};

bool IsInKelThuzadRoom(WorldObject const& unit)
{
    return unit.GetPositionX() >= 3644.f && unit.GetPositionX() <= 3800.f &&
        unit.GetPositionY() >= -5190.f && unit.GetPositionY() <= -5015.f &&
        unit.GetPositionZ() >= 130.f && unit.GetPositionZ() <= 167.f &&
        unit.IsWithinDist2d(RoomX, RoomY, 96.f);
}

bool IsRoomPlayer(Unit const& unit)
{
    return unit.IsPlayer() && unit.IsAlive() && !static_cast<Player const&>(unit).IsGameMaster() && IsInKelThuzadRoom(unit);
}

std::vector<Player*> GetRoomPlayers(Map& map)
{
    std::vector<Player*> players;
    for (auto const& reference : map.GetPlayers())
        if (Player* player = reference.getSource(); player && IsRoomPlayer(*player))
            players.push_back(player);
    return players;
}

std::vector<Creature*> GetPortals(Map& map, char const* group, uint32 entry)
{
    std::vector<Creature*> portals;
    if (auto const* creatures = map.GetCreatures(group))
        for (Creature* creature : *creatures)
            if (creature && creature->IsInWorld() && creature->IsAlive() && creature->GetEntry() == entry)
                portals.push_back(creature);
    return portals;
}

bool IsShackled(Creature const& guardian)
{
    return std::any_of(std::begin(ShackleSpells), std::end(ShackleSpells),
        [&guardian](uint32 spell) { return guardian.HasAura(spell); });
}

void RemoveEncounterSummon(Creature& creature)
{
    if (creature.IsTemporarySummon())
        static_cast<TemporarySpawn&>(creature).UnSummon();
    else
        creature.ForcedDespawn();
}
} // namespace

struct boss_kelthuzadAI : public BossAI
{
    explicit boss_kelthuzadAI(Creature* creature) : BossAI(creature, 0),
        m_instance(dynamic_cast<instance_naxxramas*>(creature->GetInstanceData()))
    {
        SetDataType(TYPE_KELTHUZAD);
        AddOnKillText(SAY_SLAY1, SAY_SLAY2);
        AddOnDeathText(SAY_DEATH);
    }

    void Reset() override
    {
        StopEncounter();
        BossAI::Reset();
        m_creature->SetSpellList(0);
        m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER | UNIT_FLAG_UNINTERACTIBLE);
        SetReactState(REACT_PASSIVE);
        SetMeleeEnabled(false);
        SetCombatMovement(false);
    }

    void ReceiveAIEvent(AIEventType type, Unit* /*sender*/, Unit* invoker, uint32 /*misc*/) override
    {
        if (type != AI_EVENT_CUSTOM_A || !m_instance || m_phase != KelThuzadPhase::Idle || IsReturningHome() ||
            !m_creature->IsAlive() || !invoker || !IsRoomPlayer(*invoker) || m_instance->GetData(TYPE_SAPPHIRON) != DONE ||
            (m_instance->GetData(TYPE_KELTHUZAD) != NOT_STARTED && m_instance->GetData(TYPE_KELTHUZAD) != FAIL))
            return;

        m_phase = KelThuzadPhase::Waves;
        m_instance->SetData(TYPE_KELTHUZAD, IN_PROGRESS);
        DoBroadcastText(SAY_SUMMON_MINIONS, m_creature);
        DoCastSpellIfCan(nullptr, SPELL_CHANNEL_VISUAL);
    }

    void Aggro(Unit* who) override
    {
        if (CanUseAbilities())
            BossAI::Aggro(who);
    }

    void EnterEvadeMode() override
    {
        StopEncounter();
        BossAI::EnterEvadeMode();
    }

    void JustDied(Unit* killer) override
    {
        StopEncounter(true);
        BossAI::JustDied(killer);
    }

    bool CanUseAbilities() const
    {
        return m_instance && m_instance->GetData(TYPE_KELTHUZAD) == IN_PROGRESS && m_creature->IsAlive() &&
            (m_phase == KelThuzadPhase::Combat || m_phase == KelThuzadPhase::Guardians);
    }

    void UpdateAI(uint32 diff) override
    {
        if (m_phase == KelThuzadPhase::Idle)
        {
            BossAI::UpdateAI(diff);
            return;
        }

        if (m_roomCheck <= diff)
        {
            m_roomCheck = 1000;
            if (GetRoomPlayers(*m_creature->GetMap()).empty() || !IsInKelThuzadRoom(*m_creature))
            {
                EnterEvadeMode();
                return;
            }
        }
        else
            m_roomCheck -= diff;

        if (m_phase == KelThuzadPhase::Waves || m_phase == KelThuzadPhase::Transition)
        {
            UpdateOpening(diff);
            return;
        }

        if (m_phase == KelThuzadPhase::Guardians)
            UpdateGuardians(diff);
        else if (m_creature->GetHealthPercent() <= 40.f)
        {
            m_phase = KelThuzadPhase::Guardians;
            m_guardianTimer = 4000;
            DoBroadcastText(SAY_REQUEST_AID, m_creature);
        }

        BossAI::UpdateAI(diff);
    }

    void JustSummoned(Creature* summon) override
    {
        if (summon->GetEntry() == NPC_SHADOW_FISSURE)
        {
            if (CanUseAbilities())
                m_fissures.insert(summon->GetObjectGuid());
            else
                summon->ForcedDespawn(1);
        }
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        ObjectGuid const guid = summon->GetObjectGuid();
        m_openingPacks.erase(guid);
        m_marchingAdds.erase(guid);
        m_guardians.erase(guid);
        m_fissures.erase(guid);
    }

    void SummonedMovementInform(Creature* summon, uint32 type, uint32 point) override
    {
        if (type == POINT_MOTION_TYPE && point == POINT_MARCH_TO_CENTER && m_marchingAdds.count(summon->GetObjectGuid()))
            EngageRoom(*summon);
    }

    void RequestShackleCheck() { m_checkShackles = true; }

private:
    void CheckShackles()
    {
        if (m_phase != KelThuzadPhase::Guardians || !CanUseAbilities())
            return;

        std::vector<Creature*> shackled;
        for (ObjectGuid guid : m_guardians)
            if (Creature* guardian = m_creature->GetMap()->GetCreature(guid); guardian && guardian->IsAlive() && IsShackled(*guardian))
                shackled.push_back(guardian);

        if (shackled.size() <= MAX_SHACKLES)
            return;

        DoBroadcastText(SAY_KELTHUZAD_SHACKLES_1, m_creature);
        for (Creature* guardian : shackled)
            for (uint32 spell : ShackleSpells)
                guardian->RemoveAurasDueToSpell(spell);
    }

    static void EngageRoom(Creature& creature)
    {
        UnitAI* ai = creature.AI();
        if (!ai)
            return;

        Player* nearest = nullptr;
        for (Player* player : GetRoomPlayers(*creature.GetMap()))
        {
            if (!creature.CanAttack(player))
                continue;

            creature.EngageInCombatWith(player);
            if (!nearest || creature.GetDistance(player) < creature.GetDistance(nearest))
                nearest = player;
        }

        if (nearest && !creature.GetVictim())
            ai->AttackStart(nearest);
    }

    Creature* SummonAdd(uint32 entry, Creature& portal, bool opening)
    {
        float x = portal.GetPositionX(), y = portal.GetPositionY(), z = portal.GetPositionZ();
        if (opening)
            portal.GetRandomPoint(x, y, z, 10.f, x, y, z);

        Creature* summon = m_creature->SummonCreature(entry, x, y, z, portal.GetOrientation(), TEMPSPAWN_CORPSE_DESPAWN, 0);
        if (!summon)
            return nullptr;

        summon->SetCanCallForAssistance(false);
        if (opening)
        {
            m_openingPacks.insert(summon->GetObjectGuid());
            if (UnitAI* ai = summon->AI())
                ai->SetReactState(REACT_PASSIVE);
            summon->GetMotionMaster()->MoveRandomAroundPoint(x, y, z, 3.f);
        }
        else
        {
            m_marchingAdds.insert(summon->GetObjectGuid());
            if (UnitAI* ai = summon->AI())
                ai->SetReactState(REACT_AGGRESSIVE);
            summon->GetMotionMaster()->MovePoint(POINT_MARCH_TO_CENTER, RoomX, RoomY, RoomZ, FORCED_MOVEMENT_WALK);
        }
        return summon;
    }

    void UpdateOpening(uint32 diff)
    {
        m_openingTime += diff;
        if (m_phase == KelThuzadPhase::Waves && m_openingTime >= StopWavesAt)
        {
            m_phase = KelThuzadPhase::Transition;
            m_creature->InterruptNonMeleeSpells(false);
            m_creature->RemoveAurasDueToSpell(SPELL_CHANNEL_VISUAL);
            Despawn(m_openingPacks, true);
            Despawn(m_marchingAdds, true);
            DoBroadcastText(urand(SAY_AGGRO1, SAY_AGGRO3), m_creature);
        }

        if (m_openingTime >= ActivateAt)
        {
            m_phase = KelThuzadPhase::Combat;
            m_creature->SetSpellList(m_creature->GetCreatureInfo()->SpellList);
            m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER | UNIT_FLAG_UNINTERACTIBLE);
            SetCombatMovement(true);
            SetMeleeEnabled(true);
            SetReactState(REACT_AGGRESSIVE);
            EngageRoom(*m_creature);
            AddInitialCooldowns();
        }
        else if (m_phase == KelThuzadPhase::Waves && m_openingTime >= m_nextWaveCheck)
        {
            m_nextWaveCheck = m_openingTime + 250;
            SendReinforcements();
        }
    }

    void SendReinforcements()
    {
        auto const portals = GetPortals(*m_creature->GetMap(), "KEL_THUZAD_WORLD_TRIGGERS_ADDS", NPC_ALCOVE_TRIGGER);
        if (portals.size() != 7)
            return;

        for (size_t index = 0; index < std::size(Reinforcements); ++index)
        {
            Reinforcement const& wave = Reinforcements[index];
            WaveProgress& progress = m_waves[index];
            if (!progress.openingSpawned && m_openingTime >= wave.openingAt)
            {
                progress.openingSpawned = true;
                for (Creature* portal : portals)
                    for (uint32 count = 0; count < wave.openingCount; ++count)
                        SummonAdd(wave.entry, *portal, true);
            }

            if (progress.band >= wave.bands.size())
                continue;

            WaveBand const& band = wave.bands[progress.band];
            if (!band.count || m_openingTime < band.firstAt + progress.sentInBand * band.interval)
                continue;

            Creature& portal = *portals[urand(0, static_cast<uint32>(portals.size() - 1))];
            if (SummonAdd(wave.entry, portal, false) && ++progress.sentInBand == band.count)
            {
                ++progress.band;
                progress.sentInBand = 0;
            }
        }
    }

    void UpdateGuardians(uint32 diff)
    {
        if (m_checkShackles)
        {
            m_checkShackles = false;
            CheckShackles();
        }

        if (!m_guardianTimer)
            return;
        if (m_guardianTimer > diff)
        {
            m_guardianTimer -= diff;
            return;
        }

        if (!m_lichKingAnswered)
        {
            m_lichKingAnswered = true;
            if (Creature* lichKing = m_instance->GetSingleCreatureFromStorage(NPC_THE_LICHKING, true))
                DoBroadcastText(SAY_ANSWER_REQUEST, lichKing);
            m_instance->SetKelThuzadWindowsOpen(true);
            m_guardianTimer = 10000;
            return;
        }

        m_guardianTimer = 1000;
        auto const portals = GetPortals(*m_creature->GetMap(), "KEL_THUZAD_WORLD_TRIGGERS_GUARDIANS", NPC_GUARDIAN_TRIGGER);
        if (portals.empty())
            return;

        Creature const& portal = *portals[urand(0, static_cast<uint32>(portals.size() - 1))];
        if (Creature* guardian = m_creature->SummonCreature(NPC_GUARDIAN, portal.GetPositionX(), portal.GetPositionY(),
            portal.GetPositionZ(), portal.GetOrientation(), TEMPSPAWN_CORPSE_DESPAWN, 0))
        {
            m_guardians.insert(guardian->GetObjectGuid());
            EngageRoom(*guardian);
            m_guardianTimer = ++m_guardiansSummoned == GuardianLimit ? 0 : 10000;
        }
    }

    void Despawn(GuidSet& tracked, bool spareFighting = false, bool flee = false)
    {
        GuidSet summons;
        summons.swap(tracked);
        for (ObjectGuid guid : summons)
            if (Creature* summon = m_creature->GetMap()->GetCreature(guid))
            {
                if (spareFighting && summon->IsAlive() && summon->IsInCombat())
                    tracked.insert(guid);
                else
                {
                    if (flee && summon->IsAlive())
                        DoBroadcastText(EMOTE_FLEE, summon);
                    RemoveEncounterSummon(*summon);
                }
            }
    }

    void StopEncounter(bool killed = false)
    {
        m_phase = KelThuzadPhase::Idle;
        m_openingTime = 0;
        m_nextWaveCheck = 0;
        m_roomCheck = 0;
        m_waves = {};
        m_guardianTimer = 0;
        m_guardiansSummoned = 0;
        m_lichKingAnswered = false;
        m_checkShackles = false;
        m_creature->InterruptNonMeleeSpells(false);
        m_creature->RemoveAurasDueToSpell(SPELL_CHANNEL_VISUAL);
        Despawn(m_openingPacks);
        Despawn(m_marchingAdds);
        Despawn(m_guardians, false, killed);
        Despawn(m_fissures);
    }

    instance_naxxramas* const m_instance;
    KelThuzadPhase m_phase = KelThuzadPhase::Idle;
    std::array<WaveProgress, std::size(Reinforcements)> m_waves{};
    uint32 m_openingTime = 0;
    uint32 m_nextWaveCheck = 0;
    uint32 m_roomCheck = 0;
    uint32 m_guardianTimer = 0;
    uint32 m_guardiansSummoned = 0;
    bool m_lichKingAnswered = false;
    bool m_checkShackles = false;
    GuidSet m_openingPacks;
    GuidSet m_marchingAdds;
    GuidSet m_guardians;
    GuidSet m_fissures;
};

static boss_kelthuzadAI* GetKelThuzadAI(Unit* unit)
{
    return unit && unit->GetEntry() == NPC_KELTHUZAD ? dynamic_cast<boss_kelthuzadAI*>(unit->AI()) : nullptr;
}

struct npc_icecrown_guardianAI : public ScriptedAI
{
    explicit npc_icecrown_guardianAI(Creature* creature) : ScriptedAI(creature) {}

    void Reset() override
    {
        m_victim.Clear();
        m_pendingTaps = 0;
        m_creature->RemoveAurasDueToSpell(SPELL_BLOOD_TAP);
    }

    void JustReachedHome() override { m_creature->ForcedDespawn(); }

    void AttackStart(Unit* target) override
    {
        ScriptedAI::AttackStart(target);
        if (Unit* victim = m_creature->GetVictim())
            TrackVictim(*victim);
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->IsPlayer())
            ++m_pendingTaps;
    }

    void SpellHit(Unit* /*caster*/, SpellEntry const* spell) override
    {
        if (std::find(std::begin(ShackleSpells), std::end(ShackleSpells), spell->Id) == std::end(ShackleSpells) ||
            !m_creature->HasAura(spell->Id))
            return;

        if (auto* ai = GetKelThuzadAI(m_creature->GetMap()->GetCreature(m_creature->GetSpawnerGuid())))
            ai->RequestShackleCheck();
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (!m_creature->SelectHostileTarget() || !m_creature->GetVictim())
            return;

        Unit* victim = m_creature->GetVictim();
        TrackVictim(*victim);
        if (m_pendingTaps && victim->IsAlive() && DoCastSpellIfCan(victim, SPELL_BLOOD_TAP) == CAST_OK)
            --m_pendingTaps;
        DoMeleeAttackIfReady();
    }

private:
    void TrackVictim(Unit const& victim)
    {
        if (m_victim && m_victim != victim.GetObjectGuid())
            ++m_pendingTaps;
        m_victim = victim.GetObjectGuid();
    }

    ObjectGuid m_victim;
    uint32 m_pendingTaps = 0;
};

struct npc_kelthuzad_shadow_fissureAI : public ScriptedAI
{
    explicit npc_kelthuzad_shadow_fissureAI(Creature* creature) : ScriptedAI(creature)
    {
        SetReactState(REACT_PASSIVE);
        m_creature->SetCanEnterCombat(false);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!m_blastTimer)
            return;
        if (m_blastTimer > diff)
        {
            m_blastTimer -= diff;
            return;
        }

        m_blastTimer = 0;
        auto* ai = GetKelThuzadAI(m_creature->GetMap()->GetCreature(m_creature->GetSpawnerGuid()));
        if (ai && ai->CanUseAbilities())
        {
            DoCastSpellIfCan(m_creature, SPELL_VOID_BLAST, CAST_TRIGGERED);
            m_creature->ForcedDespawn(2250);
        }
        else
            m_creature->ForcedDespawn();
    }

private:
    uint32 m_blastTimer = 3000;
};

struct KelThuzadRoomTarget : public SpellScript
{
    SpellCastResult OnCheckCast(Spell* spell, bool /*strict*/) const override
    {
        auto* ai = GetKelThuzadAI(spell->GetCaster());
        Unit* target = spell->m_targets.getUnitTarget();
        if (!ai || !ai->CanUseAbilities() || !target || !target->IsAlive() || !IsInKelThuzadRoom(*target))
            return SPELL_FAILED_BAD_TARGETS;

        if (spell->m_spellInfo->Id != SPELL_FROSTBOLT && !IsRoomPlayer(*target))
            return SPELL_FAILED_BAD_TARGETS;

        if (spell->m_spellInfo->Id == SPELL_KELTHUZAD_DETONATE_MANA &&
            (target->GetPowerType() != POWER_MANA || target->HasAura(SPELL_KELTHUZAD_DETONATE_MANA)))
            return SPELL_FAILED_BAD_TARGETS;

        return SPELL_CAST_OK;
    }
};

struct KelThuzadFrostBlast : public KelThuzadRoomTarget, public AuraScript
{
    SpellCastResult OnCheckCast(Spell* spell, bool strict) const override
    {
        SpellCastResult const result = KelThuzadRoomTarget::OnCheckCast(spell, strict);
        if (result != SPELL_CAST_OK)
            return result;

        Unit* caster = spell->GetCaster();
        Unit* target = spell->m_targets.getUnitTarget();
        if (target->HasAura(SPELL_KELTHUZAD_FROST_BLAST) || target->HasCharmer() ||
            (!spell->GetScriptValue() && target == caster->GetVictim()))
            return SPELL_FAILED_BAD_TARGETS;
        return SPELL_CAST_OK;
    }

    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex /*effect*/) const override
    {
        return IsRoomPlayer(*target) && target->GetObjectGuid() == spell->m_targets.getUnitTargetGuid();
    }

    void OnSuccessfulFinish(Spell* spell) const override
    {
        if (spell->GetScriptValue())
            return;

        Unit* caster = spell->GetCaster();
        Unit* primary = spell->m_targets.getUnitTarget();
        if (!primary || !primary->GetSpellAuraHolder(SPELL_KELTHUZAD_FROST_BLAST, caster->GetObjectGuid()))
            return;

        if (urand(0, 1))
            DoBroadcastText(SAY_FROST_BLAST, caster);

        auto candidates = GetRoomPlayers(*caster->GetMap());
        GuidSet visited{primary->GetObjectGuid()};
        std::vector<Unit*> frozen{primary};
        for (size_t index = 0; index < frozen.size(); ++index)
            for (Player* candidate : candidates)
            {
                if (candidate->HasAura(SPELL_KELTHUZAD_FROST_BLAST) || !frozen[index]->IsWithinDistInMap(candidate, 10.f) ||
                    !visited.insert(candidate->GetObjectGuid()).second)
                    continue;

                SpellCastArgs args;
                args.SetTarget(candidate).SetScriptValue(1);
                caster->CastSpell(args, SPELL_KELTHUZAD_FROST_BLAST, TRIGGERED_OLD_TRIGGERED | TRIGGERED_IGNORE_COOLDOWNS);
                if (candidate->GetSpellAuraHolder(SPELL_KELTHUZAD_FROST_BLAST, caster->GetObjectGuid()))
                    frozen.push_back(candidate);
            }
    }

    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        data.spellInfo = nullptr;
        Unit* caster = aura->GetCaster();
        auto* ai = GetKelThuzadAI(caster);
        Unit* target = aura->GetTarget();
        if (!ai || !ai->CanUseAbilities() || aura->GetAuraTicks() > 4 || !IsRoomPlayer(*target))
            return;

        int32 damage = target->GetMaxHealth() * 26 / 100;
        target->CastCustomSpell(target, SPELL_FROST_BLAST_DAMAGE, &damage, nullptr, nullptr,
            TRIGGERED_OLD_TRIGGERED, nullptr, aura, caster->GetObjectGuid());
    }
};

struct ChainsKelThuzad : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effect*/) const override
    {
        Unit* caster = spell->GetCaster();
        auto* ai = GetKelThuzadAI(caster);
        if (!ai || !ai->CanUseAbilities())
            return;

        auto players = GetRoomPlayers(*caster->GetMap());
        players.erase(std::remove_if(players.begin(), players.end(),
            [](Player const* player) { return player->HasCharmer(); }), players.end());
        if (players.size() <= 1)
            return;

        SelectAttackingTargetParams range;
        range.range.minRange = 0.f;
        range.range.maxRange = 100.f;
        std::vector<Unit*> targets;
        caster->SelectAttackingTargets(targets, ATTACKING_TARGET_ALL_SUITABLE, 0, nullptr, SELECT_FLAG_PLAYER, range);
        targets.erase(std::remove_if(targets.begin(), targets.end(), [&](Unit const* target)
        {
            return !IsRoomPlayer(*target) || target->HasCharmer();
        }), targets.end());

        std::shuffle(targets.begin(), targets.end(), *GetRandomGenerator());
        Unit* tank = caster->GetVictim();
        if (auto itr = std::find(targets.begin(), targets.end(), tank); itr != targets.end())
            std::iter_swap(targets.begin(), itr);

        size_t const count = std::min({targets.size(), players.size() - 1, size_t(5)});
        bool controlled = false;
        for (size_t index = 0; index < count; ++index)
        {
            Unit* target = targets[index];
            caster->CastSpell(target, SPELL_KELTHUZAD_CHAINS, TRIGGERED_OLD_TRIGGERED);
            if (target->HasCharmer(caster->GetObjectGuid()))
                controlled = true;
        }

        if (controlled)
            DoBroadcastText(urand(0, 1) ? SAY_CHAIN1 : SAY_CHAIN2, caster);
    }
};

struct KelThuzadChainsEffect : public AuraScript
{
    void OnAfterApply(Aura* aura, bool apply) const override
    {
        if (aura->GetEffIndex() != EFFECT_INDEX_0)
            return;

        Unit* target = aura->GetTarget();
        if (!apply)
        {
            target->RemoveAurasDueToSpell(SPELL_KELTHUZAD_CHAINS_SCALE);
            return;
        }

        if (Unit* caster = aura->GetCaster(); caster && target->HasCharmer(caster->GetObjectGuid()))
        {
            caster->getThreatManager().modifyThreatPercent(target, -100);
            target->CastSpell(target, SPELL_KELTHUZAD_CHAINS_SCALE, TRIGGERED_OLD_TRIGGERED);
        }
    }
};

struct DetonateManaKelThuzad : public KelThuzadRoomTarget, public AuraScript
{
    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        data.spellInfo = nullptr;
        auto* ai = GetKelThuzadAI(aura->GetCaster());
        Unit* target = aura->GetTarget();
        if (!ai || !ai->CanUseAbilities() || aura->GetAuraTicks() != 1 || !IsRoomPlayer(*target))
            return;

        data.spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(SPELL_MANA_EXPLOSION);
        if (!data.spellInfo)
            return;

        data.caster = target;
        data.target = nullptr;
        data.basePoints[0] = target->GetPower(POWER_MANA) / 2;
        target->ModifyPower(POWER_MANA, -data.basePoints[0]);
    }
};

void AddSC_boss_kelthuzad()
{
    Script* script = new Script;
    script->Name = "boss_kelthuzad";
    script->GetAI = &GetNewAIInstance<boss_kelthuzadAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "npc_icecrown_guardian";
    script->GetAI = &GetNewAIInstance<npc_icecrown_guardianAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "npc_kelthuzad_shadow_fissure";
    script->GetAI = &GetNewAIInstance<npc_kelthuzad_shadow_fissureAI>;
    script->RegisterSelf();

    RegisterSpellScript<KelThuzadRoomTarget>("spell_kel_thuzad_room_target");
    RegisterSpellScript<ChainsKelThuzad>("spell_chains_kel_thuzad");
    RegisterSpellScript<KelThuzadChainsEffect>("spell_kel_thuzad_chains_effect");
    RegisterSpellScript<KelThuzadFrostBlast>("spell_kel_thuzad_frost_blast");
    RegisterSpellScript<DetonateManaKelThuzad>("spell_detonate_mana_kt");
}
