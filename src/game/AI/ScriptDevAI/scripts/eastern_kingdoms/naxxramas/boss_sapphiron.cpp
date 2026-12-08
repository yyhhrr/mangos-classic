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

/* ContentData
boss_sapphiron
go_sapphiron_birth
EndContentData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Entities/TemporarySpawn.h"
#include "naxxramas.h"

namespace
{
enum
{
    EMOTE_BREATH                 = 7213,
    EMOTE_GENERIC_ENRAGED        = 2384,

    SPELL_DOUBLE_ATTACK          = 19818,
    SPELL_FROST_AURA             = 28529,
    SPELL_BERSERK                = 26662,
    SPELL_SUMMON_BLIZZARD        = 28561,
    SPELL_DRAGON_HOVER           = 18430,
    SPELL_ICEBOLT_INIT           = 28526,
    SPELL_ICEBLOCK_SUMMON        = 28535,
    SPELL_FROST_BREATH_VISUAL    = 30101,
    SPELL_FROST_BREATH           = 28524,
    SPELL_FROST_BREATH_ENTRANCE  = 29318,
    SPELL_SUMMON_WING_BUFFET     = 29329,
    SPELL_VANISH_PURGE           = 18461,

    NPC_BLIZZARD                 = 16474,
    NPC_WING_BUFFET              = 17025,
    GO_ICE_BLOCK                 = 181247,
    SPELLSET_GROUND              = 1598901,
    POINT_LIFT_OFF               = 1,
    POINT_BLIZZARD_DRIFT         = 2,
};

constexpr float LiftOffX = 3522.386f;
constexpr float LiftOffY = -5236.784f;
constexpr float LiftOffZ = 137.709f;
constexpr uint32 MaxIcebolts = 5;
constexpr auto IceboltTravelGrace = 2500ms;
constexpr uint32 IceBlockLifetime = 60;

enum class SapphironPhase
{
    Ground,
    MovingToCenter,
    Air,
    Breathing,
    Landing,
};

enum SapphironTimers
{
    SAPPHIRON_BERSERK,
    SAPPHIRON_TAKEOFF,
    SAPPHIRON_REACH_CENTER,
    SAPPHIRON_ICEBOLT,
    SAPPHIRON_BREATH_RETRY,
    SAPPHIRON_AIR_TIMEOUT,
    SAPPHIRON_LAND,
    SAPPHIRON_CHECK_ROOM,
    SAPPHIRON_DRIFT_BLIZZARDS,
};

bool IsInSapphironRoom(WorldObject const& object)
{
    // The WMO group also includes the entrance tunnel. Bound the chamber at both passages.
    return object.GetPositionY() >= -5320.0f && object.GetPositionY() <= -5158.0f &&
        object.GetPositionZ() >= 120.0f && object.GetPositionZ() <= 165.0f &&
        object.IsWithinDist2d(LiftOffX, LiftOffY, 105.0f);
}

bool IsSapphironTarget(Unit const& unit)
{
    if (!unit.IsAlive())
        return false;

    Player const* player = unit.GetBeneficiaryPlayer();
    return !player || !player->IsGameMaster();
}

bool IceBlockShields(GameObject const& block, Unit const& target)
{
    // Use the position at impact and the footprint of the ice block display model.
    constexpr float iceRadius = 1.8f;
    constexpr float eyeHeight = 1.5f;
    float const dx = target.GetPositionX() - LiftOffX;
    float const dy = target.GetPositionY() - LiftOffY;
    float const rayLengthSquared = dx * dx + dy * dy;
    if (rayLengthSquared <= 0.0f)
        return false;

    float const blockX = block.GetPositionX() - LiftOffX;
    float const blockY = block.GetPositionY() - LiftOffY;
    float const alongRay = (dx * blockX + dy * blockY) / rayLengthSquared;
    if (alongRay <= 0.0f || alongRay >= 1.0f)
        return false;

    float const offsetX = blockX - alongRay * dx;
    float const offsetY = blockY - alongRay * dy;
    float const height = LiftOffZ + eyeHeight + alongRay * (target.GetPositionZ() - LiftOffZ) - block.GetPositionZ();
    return offsetX * offsetX + offsetY * offsetY <= iceRadius * iceRadius && height >= -1.0f && height <= 4.0f;
}

void ExtendIceAura(Unit& target, uint32 spell, ObjectGuid caster)
{
    if (SpellAuraHolder* holder = target.GetSpellAuraHolder(spell, caster))
    {
        holder->SetAuraMaxDuration(IceBlockLifetime * IN_MILLISECONDS);
        holder->SetAuraDuration(holder->GetAuraMaxDuration());
        holder->UpdateAuraDuration();
    }
}
} // namespace

struct boss_sapphironAI : public BossAI
{
    explicit boss_sapphironAI(Creature* creature) : BossAI(creature, 0), m_instance(creature->GetInstanceData())
    {
        SetDataType(TYPE_SAPPHIRON);
        AddCustomAction(SAPPHIRON_BERSERK, true, [this] { Berserk(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_TAKEOFF, true, [this] { MoveToTakeoffPoint(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_REACH_CENTER, true, [this] { FinishMovingToCenter(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_ICEBOLT, true, [this] { PrepareIcebolt(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_BREATH_RETRY, true, [this] { CastBreath(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_AIR_TIMEOUT, true, [this] { RecoverAirPhase(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_LAND, true, [this] { ReturnToGround(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_CHECK_ROOM, true, [this] { CheckRoom(); }, TIMER_COMBAT_COMBAT);
        AddCustomAction(SAPPHIRON_DRIFT_BLIZZARDS, true, [this] { DriftBlizzards(); }, TIMER_COMBAT_COMBAT);
    }

    void Reset() override
    {
        StopEncounter();
        BossAI::Reset();
        m_creature->SetSpellList(SPELLSET_GROUND);
        DoCastSpellIfCan(nullptr, SPELL_DOUBLE_ATTACK, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void Aggro(Unit* who) override
    {
        BossAI::Aggro(who);
        if (!IsEncounterActive())
            return;

        DoCastSpellIfCan(nullptr, SPELL_FROST_AURA, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
        ResetTimer(SAPPHIRON_BERSERK, 15min);
        ResetTimer(SAPPHIRON_TAKEOFF, 45s);
        ResetTimer(SAPPHIRON_CHECK_ROOM, 1s);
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

    void MovementInform(uint32 type, uint32 pointId) override
    {
        if (type == POINT_MOTION_TYPE && pointId == POINT_LIFT_OFF)
            FinishMovingToCenter();
    }

    void OnSpellCastStateChange(Spell const* spell, bool state, WorldObject* target) override
    {
        if ((spell->m_spellInfo->Id == SPELL_SAPPHIRON_ICEBOLT || spell->m_spellInfo->Id == SPELL_ICEBOLT_INIT) &&
            m_phase != SapphironPhase::Ground)
        {
            m_creature->SetTarget(nullptr);
            return;
        }
        BossAI::OnSpellCastStateChange(spell, state, target);
    }

    void JustSummoned(Creature* summon) override
    {
        if (summon->GetEntry() != NPC_BLIZZARD && summon->GetEntry() != NPC_WING_BUFFET)
            return;

        if (!IsEncounterActive())
        {
            DespawnHazard(*summon);
            return;
        }

        if (summon->GetEntry() == NPC_WING_BUFFET)
        {
            m_wingBuffets.insert(summon->GetObjectGuid());
            return;
        }

        summon->SetCanEnterCombat(false);
        if (UnitAI* ai = summon->AI())
            ai->SetReactState(REACT_PASSIVE);

        if (m_blizzards.insert(summon->GetObjectGuid()).second)
        {
            DriftBlizzard(*summon, GetRoomPlayers());
            ResetIfNotStarted(SAPPHIRON_DRIFT_BLIZZARDS, 8s);
        }
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        m_blizzards.erase(summon->GetObjectGuid());
        m_wingBuffets.erase(summon->GetObjectGuid());
    }

    void JustSummoned(GameObject* go) override
    {
        if (go->GetEntry() != GO_ICE_BLOCK || !m_iceBlockOwner)
            return;

        go->SetGoState(GO_STATE_READY);
        go->SetRespawnTime(IceBlockLifetime);
        m_iceBlocks.emplace(m_iceBlockOwner, go->GetObjectGuid());
    }

    void SpellHitTarget(Unit* target, SpellEntry const* spell, SpellMissInfo miss) override
    {
        if (spell->Id == SPELL_SAPPHIRON_FROST_AURA_DAMAGE && miss == SPELL_MISS_NONE &&
            target->GetSpellAuraHolder(spell->Id, m_creature->GetObjectGuid()))
            m_frostAuraTargets.insert(target->GetObjectGuid());
    }

    bool IsEncounterActive() const
    {
        return m_instance && m_instance->GetData(TYPE_SAPPHIRON) == IN_PROGRESS &&
            m_creature->IsAlive() && m_creature->IsInCombat();
    }

    uint64 GetAirRound() const { return m_airRound; }

    void LaunchIcebolt()
    {
        if (m_phase != SapphironPhase::Air || !IsEncounterActive() || m_iceboltAttempts >= MaxIcebolts)
            return;

        auto players = GetRoomPlayers();
        players.erase(std::remove_if(players.begin(), players.end(), [this](Player const* player)
        {
            return m_iceboltExcluded.count(player->GetObjectGuid()) || player->HasAura(SPELL_SAPPHIRON_ICEBOLT);
        }), players.end());

        if (players.empty())
        {
            DisableTimer(SAPPHIRON_ICEBOLT);
            CastBreath();
            return;
        }

        Player* target = players[urand(0, static_cast<uint32>(players.size() - 1))];
        m_iceboltExcluded.insert(target->GetObjectGuid());
        ++m_iceboltAttempts;
        m_creature->CastSpell(target, SPELL_SAPPHIRON_ICEBOLT, TRIGGERED_OLD_TRIGGERED);
        // The primer takes two seconds. Let the previous missile's splash resolve before the next selection.
        ResetTimer(SAPPHIRON_ICEBOLT, m_iceboltAttempts == MaxIcebolts ? IceboltTravelGrace : 1500ms);
    }

    void RecordIceboltHit(Unit const& target, uint64 round)
    {
        if (m_phase == SapphironPhase::Air && IsEncounterActive() && round == m_airRound && target.IsPlayer())
            m_iceboltExcluded.insert(target.GetObjectGuid());
    }

    void CreateIceBlock(Unit& target, uint64 round)
    {
        if (m_phase != SapphironPhase::Air || !IsEncounterActive() || round != m_airRound || !target.IsPlayer() ||
            !target.IsAlive() || m_iceBlocks.count(target.GetObjectGuid()) ||
            !target.GetSpellAuraHolder(SPELL_SAPPHIRON_ICEBOLT, m_creature->GetObjectGuid()))
            return;

        m_iceBlockOwner = target.GetObjectGuid();
        target.CastSpell(target.GetPositionX(), target.GetPositionY(), target.GetPositionZ(),
            SPELL_ICEBLOCK_SUMMON, TRIGGERED_OLD_TRIGGERED, nullptr, nullptr, m_creature->GetObjectGuid());
        m_iceBlockOwner = ObjectGuid();

        if (!m_iceBlocks.count(target.GetObjectGuid()))
        {
            target.RemoveAurasByCasterSpell(SPELL_SAPPHIRON_ICEBOLT, m_creature->GetObjectGuid());
            return;
        }

        target.CastSpell(&target, SPELL_SAPPHIRON_ICEBOLT_IMMUNITY, TRIGGERED_OLD_TRIGGERED);
        ExtendIceAura(target, SPELL_SAPPHIRON_ICEBOLT, m_creature->GetObjectGuid());
        ExtendIceAura(target, SPELL_SAPPHIRON_ICEBOLT_IMMUNITY, target.GetObjectGuid());
    }

    bool CanHitWithBreath(Unit const& target, bool entrance) const
    {
        if (m_phase != SapphironPhase::Breathing || !IsEncounterActive() || !IsSapphironTarget(target) ||
            IsInSapphironRoom(target) == entrance || target.HasAura(SPELL_VANISH_PURGE))
            return false;

        if (entrance)
            return true;

        for (auto const& [player, blockGuid] : m_iceBlocks)
        {
            GameObject* block = m_creature->GetMap()->GetGameObject(blockGuid);
            if (block && block->IsInWorld() && block->IsCollisionEnabled() &&
                (player == target.GetObjectGuid() || IceBlockShields(*block, target)))
                return false;
        }
        return true;
    }

    void FinishBreath()
    {
        if (m_phase != SapphironPhase::Breathing || !IsEncounterActive())
            return;

        m_creature->CastSpell(nullptr, SPELL_FROST_BREATH_ENTRANCE, TRIGGERED_OLD_TRIGGERED);
        BeginLanding();
    }

    void RefreshFrostAura()
    {
        for (auto itr = m_frostAuraTargets.begin(); itr != m_frostAuraTargets.end();)
        {
            Unit* target = m_creature->GetMap()->GetUnit(*itr);
            SpellAuraHolder* holder = target ? target->GetSpellAuraHolder(
                SPELL_SAPPHIRON_FROST_AURA_DAMAGE, m_creature->GetObjectGuid()) : nullptr;
            if (!holder || !target->IsAlive())
            {
                itr = m_frostAuraTargets.erase(itr);
                continue;
            }

            if (IsInSapphironRoom(*target))
            {
                // Refresh the holder without resetting its two-second damage timer.
                holder->SetAuraDuration(holder->GetAuraMaxDuration());
                holder->UpdateAuraDuration();
            }
            ++itr;
        }
    }

private:
    std::vector<Player*> GetRoomPlayers() const
    {
        std::vector<Player*> players;
        for (auto const& reference : m_creature->GetMap()->GetPlayers())
            if (Player* player = reference.getSource(); player && player->IsAlive() &&
                !player->IsGameMaster() && IsInSapphironRoom(*player))
                players.push_back(player);
        return players;
    }

    void Berserk()
    {
        if (!IsEncounterActive())
            return;

        if (DoCastSpellIfCan(nullptr, SPELL_BERSERK, CAST_TRIGGERED) == CAST_OK)
            DoBroadcastText(EMOTE_GENERIC_ENRAGED, m_creature);
        else
            ResetTimer(SAPPHIRON_BERSERK, 1s);
    }

    void CheckRoom()
    {
        if (!IsEncounterActive())
            return;

        bool const onFloor = m_phase == SapphironPhase::Ground || m_phase == SapphironPhase::MovingToCenter;
        if ((onFloor && !IsInSapphironRoom(*m_creature)) || GetRoomPlayers().empty())
            EnterEvadeMode();
        else
            ResetTimer(SAPPHIRON_CHECK_ROOM, 1s);
    }

    void MoveToTakeoffPoint()
    {
        if (m_phase != SapphironPhase::Ground || !IsEncounterActive() || m_creature->GetHealthPercent() <= 10.f)
            return;

        m_phase = SapphironPhase::MovingToCenter;
        m_creature->SetSpellList(0);
        m_creature->InterruptNonMeleeSpells(false);
        m_creature->AttackStop();
        m_creature->SetTarget(nullptr);
        SetCombatMovement(false);
        SetMeleeEnabled(false);
        SetCombatScriptStatus(true);
        StopTargeting(true);
        m_creature->GetMotionMaster()->MovePoint(POINT_LIFT_OFF, LiftOffX, LiftOffY, LiftOffZ);
        ResetTimer(SAPPHIRON_REACH_CENTER, 10s);
    }

    void FinishMovingToCenter()
    {
        if (m_phase != SapphironPhase::MovingToCenter || !IsEncounterActive())
            return;

        DisableTimer(SAPPHIRON_REACH_CENTER);
        if (!m_creature->IsWithinDist2d(LiftOffX, LiftOffY, 2.5f) ||
            std::abs(m_creature->GetPositionZ() - LiftOffZ) > 3.f || m_creature->GetHealthPercent() <= 10.f)
        {
            ReturnToGround();
            if (m_creature->GetHealthPercent() > 10.f)
                ResetTimer(SAPPHIRON_TAKEOFF, 10s);
            return;
        }

        m_phase = SapphironPhase::Air;
        ++m_airRound;
        m_iceboltAttempts = 0;
        m_iceboltExcluded.clear();
        SetDeathPrevention(true);
        DoCastSpellIfCan(m_creature, SPELL_SUMMON_WING_BUFFET, CAST_TRIGGERED);
        m_creature->HandleEmote(EMOTE_ONESHOT_LIFTOFF);
        m_creature->SetHover(true);
        m_creature->CastSpell(nullptr, SPELL_DRAGON_HOVER, TRIGGERED_OLD_TRIGGERED);
        ResetTimer(SAPPHIRON_ICEBOLT, 2s);
        ResetTimer(SAPPHIRON_AIR_TIMEOUT, 30s);
    }

    void PrepareIcebolt()
    {
        if (m_phase != SapphironPhase::Air || !IsEncounterActive())
            return;

        if (m_iceboltAttempts >= MaxIcebolts)
        {
            CastBreath();
            return;
        }

        // A cancelled primer or a failed launch leaves this retry armed.
        ResetTimer(SAPPHIRON_ICEBOLT, 3s);
        DoCastSpellIfCan(nullptr, SPELL_ICEBOLT_INIT);
    }

    void CastBreath()
    {
        if ((m_phase != SapphironPhase::Air && m_phase != SapphironPhase::Breathing) || !IsEncounterActive())
            return;

        if (m_phase == SapphironPhase::Air)
        {
            DisableTimer(SAPPHIRON_ICEBOLT);
            m_phase = SapphironPhase::Breathing;
            DespawnHazards(m_wingBuffets);
            ResetTimer(SAPPHIRON_AIR_TIMEOUT, 25s);
        }
        if (DoCastSpellIfCan(nullptr, SPELL_FROST_BREATH) == CAST_OK)
        {
            m_creature->CastSpell(nullptr, SPELL_FROST_BREATH_VISUAL, TRIGGERED_OLD_TRIGGERED);
            DoBroadcastText(EMOTE_BREATH, m_creature);
            ResetTimer(SAPPHIRON_BREATH_RETRY, 9s);
        }
        else
            ResetTimer(SAPPHIRON_BREATH_RETRY, 1s);
    }

    void RecoverAirPhase()
    {
        if (!IsEncounterActive())
            return;

        if (m_phase == SapphironPhase::Air)
            CastBreath();
        else if (m_phase == SapphironPhase::Breathing)
        {
            m_creature->InterruptNonMeleeSpells(false);
            BeginLanding();
        }
    }

    void BeginLanding()
    {
        ClearIceBlocks();
        DisableTimer(SAPPHIRON_BREATH_RETRY);
        DisableTimer(SAPPHIRON_AIR_TIMEOUT);
        m_phase = SapphironPhase::Landing;
        m_creature->HandleEmote(EMOTE_ONESHOT_LAND);
        ResetTimer(SAPPHIRON_LAND, 2s);
    }

    void ReturnToGround()
    {
        if ((m_phase != SapphironPhase::Landing && m_phase != SapphironPhase::MovingToCenter) || !IsEncounterActive())
            return;

        RestoreGroundState();
        m_creature->SetSpellList(SPELLSET_GROUND);
        m_creature->GetMotionMaster()->Clear(false);
        m_creature->SelectHostileTarget();
        if (m_creature->GetHealthPercent() > 10.f)
            ResetTimer(SAPPHIRON_TAKEOFF, 67s);
    }

    void RestoreGroundState()
    {
        m_phase = SapphironPhase::Ground;
        SetDeathPrevention(false);
        SetCombatMovement(true);
        SetMeleeEnabled(true);
        SetCombatScriptStatus(false);
        StopTargeting(false);
        m_creature->RemoveAurasDueToSpell(SPELL_DRAGON_HOVER);
        m_creature->SetHover(false);
    }

    void ClearIceBlocks()
    {
        for (auto const& [playerGuid, goGuid] : m_iceBlocks)
        {
            if (GameObject* go = m_creature->GetMap()->GetGameObject(goGuid))
                go->Delete();
            if (Unit* player = m_creature->GetMap()->GetUnit(playerGuid))
            {
                player->RemoveAurasByCasterSpell(SPELL_SAPPHIRON_ICEBOLT, m_creature->GetObjectGuid());
                player->RemoveAurasByCasterSpell(SPELL_SAPPHIRON_ICEBOLT_IMMUNITY, playerGuid);
            }
        }
        m_iceBlocks.clear();
        m_iceboltExcluded.clear();
        m_iceBlockOwner = ObjectGuid();
    }

    static void DespawnHazard(Creature& creature)
    {
        creature.RemoveAllDynObjects();
        if (creature.IsTemporarySummon())
            static_cast<TemporarySpawn&>(creature).UnSummon();
        else
            creature.ForcedDespawn();
    }

    void DespawnHazards(GuidSet& tracked)
    {
        GuidSet hazards;
        hazards.swap(tracked);
        for (ObjectGuid guid : hazards)
            if (Creature* hazard = m_creature->GetMap()->GetCreature(guid))
                DespawnHazard(*hazard);
    }

    static void DriftBlizzard(Creature& blizzard, std::vector<Player*> const& players)
    {
        std::vector<Player*> destinations;
        for (Player* player : players)
            if (!blizzard.IsWithinDistInMap(player, 10.f))
                destinations.push_back(player);

        if (destinations.empty())
        {
            if (blizzard.GetPositionY() > -5315.0f && blizzard.GetPositionY() < -5163.0f &&
                blizzard.IsWithinDist2d(LiftOffX, LiftOffY, 100.0f))
                blizzard.GetMotionMaster()->MoveRandomAroundPoint(blizzard.GetPositionX(), blizzard.GetPositionY(), blizzard.GetPositionZ(), 4.0f);
            else
                blizzard.GetMotionMaster()->MovePoint(POINT_BLIZZARD_DRIFT, LiftOffX, LiftOffY, LiftOffZ, FORCED_MOVEMENT_WALK);
            return;
        }

        Player* target = destinations[urand(0, static_cast<uint32>(destinations.size() - 1))];
        blizzard.GetMotionMaster()->MovePoint(POINT_BLIZZARD_DRIFT, target->GetPositionX(),
            target->GetPositionY(), target->GetPositionZ(), FORCED_MOVEMENT_WALK);
    }

    void DriftBlizzards()
    {
        if (!IsEncounterActive() || m_blizzards.empty())
            return;

        auto const players = GetRoomPlayers();
        for (auto itr = m_blizzards.begin(); itr != m_blizzards.end();)
        {
            if (Creature* blizzard = m_creature->GetMap()->GetCreature(*itr); blizzard && blizzard->IsInWorld() && blizzard->IsAlive())
            {
                DriftBlizzard(*blizzard, players);
                ++itr;
            }
            else
                itr = m_blizzards.erase(itr);
        }

        if (!m_blizzards.empty())
            ResetTimer(SAPPHIRON_DRIFT_BLIZZARDS, RandomTimer(8s, 10s));
    }

    void StopEncounter()
    {
        for (uint32 timer : {SAPPHIRON_BERSERK, SAPPHIRON_TAKEOFF, SAPPHIRON_REACH_CENTER, SAPPHIRON_ICEBOLT,
            SAPPHIRON_BREATH_RETRY, SAPPHIRON_AIR_TIMEOUT, SAPPHIRON_LAND, SAPPHIRON_CHECK_ROOM, SAPPHIRON_DRIFT_BLIZZARDS})
            DisableTimer(timer);

        ++m_airRound;
        m_creature->SetSpellList(0);
        m_creature->InterruptNonMeleeSpells(false);
        m_creature->RemoveAurasDueToSpell(SPELL_FROST_AURA);
        RestoreGroundState();
        ClearIceBlocks();
        DespawnHazards(m_wingBuffets);
        DespawnHazards(m_blizzards);
        for (ObjectGuid guid : m_frostAuraTargets)
            if (Unit* target = m_creature->GetMap()->GetUnit(guid))
                target->RemoveAurasByCasterSpell(SPELL_SAPPHIRON_FROST_AURA_DAMAGE, m_creature->GetObjectGuid());
        m_frostAuraTargets.clear();
    }

    InstanceData* const m_instance;
    SapphironPhase m_phase = SapphironPhase::Ground;
    uint64 m_airRound = 0;
    uint32 m_iceboltAttempts = 0;
    ObjectGuid m_iceBlockOwner;
    GuidSet m_iceboltExcluded;
    std::map<ObjectGuid, ObjectGuid> m_iceBlocks;
    GuidSet m_wingBuffets;
    GuidSet m_blizzards;
    GuidSet m_frostAuraTargets;
};

static boss_sapphironAI* GetSapphironAI(Unit* unit)
{
    return unit ? dynamic_cast<boss_sapphironAI*>(unit->AI()) : nullptr;
}

bool GOUse_go_sapphiron_birth(Player* player, GameObject* go)
{
    InstanceData* instance = go->GetInstanceData();
    if (!player || !player->IsAlive() || player->IsGameMaster() || !instance || instance->GetData(TYPE_SAPPHIRON) != NOT_STARTED)
        return true;

    instance->SetData(TYPE_SAPPHIRON, SPECIAL);
    return false;
}

// 28526 - Untargeted Icebolt primer.
struct SapphironIceboltPrimer : public SpellScript
{
    void OnSuccessfulFinish(Spell* spell) const override
    {
        if (auto* ai = GetSapphironAI(spell->GetCaster()))
            ai->LaunchIcebolt();
    }
};

// 28522 - Icebolt projectile. Only the primary target becomes a tomb.
struct SapphironIcebolt : public SpellScript
{
    void OnInit(Spell* spell) const override
    {
        if (auto* ai = GetSapphironAI(spell->GetCaster()))
            spell->SetScriptValue(ai->GetAirRound());
    }

    void OnHit(Spell* spell, SpellMissInfo miss) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (miss == SPELL_MISS_NONE && spell->GetTotalTargetDamage() && target &&
            target->GetObjectGuid() != spell->m_targets.getUnitTargetGuid())
            if (auto* ai = GetSapphironAI(spell->GetCaster()))
                ai->RecordIceboltHit(*target, spell->GetScriptValue());
    }

    void OnAfterHit(Spell* spell) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (target && target->GetObjectGuid() == spell->m_targets.getUnitTargetGuid())
            if (auto* ai = GetSapphironAI(spell->GetCaster()))
                ai->CreateIceBlock(*target, spell->GetScriptValue());
    }
};

// 28524 - Frost Breath. Resolve the entrance spell and remove the tombs after the damage hits.
struct SapphironFrostBreath : public SpellScript
{
    void OnInit(Spell* spell) const override
    {
        spell->SetEffectSkipMask((1u << EFFECT_INDEX_1) | (1u << EFFECT_INDEX_2));
    }

    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex) const override
    {
        auto* ai = GetSapphironAI(spell->GetCaster());
        return ai && ai->CanHitWithBreath(*target, false);
    }

    void OnSuccessfulFinish(Spell* spell) const override
    {
        if (auto* ai = GetSapphironAI(spell->GetCaster()))
            ai->FinishBreath();
    }
};

// 29318 - The separate explosion at the entrance to Sapphiron's chamber.
struct SapphironEntranceBreath : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex) const override
    {
        auto* ai = GetSapphironAI(spell->GetCaster());
        return ai && ai->CanHitWithBreath(*target, true);
    }
};

// 28529 - The boss refreshes the player auras without replacing them.
struct SapphironFrostAura : public AuraScript
{
    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        if (auto* ai = GetSapphironAI(aura->GetTarget()); ai && ai->IsEncounterActive())
            ai->RefreshFrostAura();
        else
            data.spellInfo = nullptr;
    }
};

// 28531 - Stable periodic damage for each living target in the chamber.
struct SapphironFrostAuraDamage : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex) const override
    {
        return IsSapphironTarget(*target) && IsInSapphironRoom(*target) &&
            !target->GetSpellAuraHolder(SPELL_SAPPHIRON_FROST_AURA_DAMAGE, spell->GetCaster()->GetObjectGuid());
    }
};

// Life Drain and Blizzard select living players in the chamber.
struct SapphironPlayerTarget : public SpellScript
{
    bool OnCheckTarget(Spell const*, Unit* target, SpellEffectIndex) const override
    {
        return target->IsPlayer() && IsSapphironTarget(*target) && IsInSapphironRoom(*target);
    }
};

// 28560 - The summoned creature pulses Chill as it moves.
struct SummonBlizzard : public SapphironPlayerTarget
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex) const override
    {
        if (Unit* target = spell->GetUnitTarget())
            target->CastSpell(target, SPELL_SUMMON_BLIZZARD, TRIGGERED_OLD_TRIGGERED, nullptr, nullptr, spell->GetCaster()->GetObjectGuid());
    }
};

// 28547 - The ground object plays the Blizzard visual. The same cast applies damage and slow.
struct SapphironBlizzardVisual : public AuraScript
{
    bool OnPersistentAreaAuraCheckTarget(DynamicObject*, Unit*) const override { return false; }
};

void AddSC_boss_sapphiron()
{
    Script* script = new Script;
    script->Name = "boss_sapphiron";
    script->GetAI = &GetNewAIInstance<boss_sapphironAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "go_sapphiron_birth";
    script->pGOUse = &GOUse_go_sapphiron_birth;
    script->RegisterSelf();

    RegisterSpellScript<SapphironIceboltPrimer>("spell_sapphiron_icebolt_primer");
    RegisterSpellScript<SapphironIcebolt>("spell_sapphiron_icebolt");
    RegisterSpellScript<SapphironFrostBreath>("spell_sapphiron_frost_breath");
    RegisterSpellScript<SapphironEntranceBreath>("spell_sapphiron_entrance_breath");
    RegisterSpellScript<SapphironFrostAura>("spell_sapphiron_frost_aura");
    RegisterSpellScript<SapphironFrostAuraDamage>("spell_sapphiron_frost_aura_damage");
    RegisterSpellScript<SapphironPlayerTarget>("spell_sapphiron_life_drain");
    RegisterSpellScript<SapphironBlizzardVisual>("spell_sapphiron_blizzard_visual");
    RegisterSpellScript<SummonBlizzard>("spell_sapphiron_blizzard");
}
