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
SDName: Boss_Thaddius
SD%Complete: 100
SDComment:
SDCategory: Naxxramas
EndScriptData */

/* ContentData
boss_thaddius
boss_stalagg
boss_feugen
EndContentData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Maps/GridMap.h"
#include "naxxramas.h"

namespace
{
enum
{
    SAY_STAL_AGGRO               = 13083,
    SAY_STAL_SLAY                = 13085,
    SAY_STAL_DEATH               = 13084,
    SAY_FEUG_AGGRO               = 13023,
    SAY_FEUG_SLAY                = 13025,
    SAY_FEUG_DEATH               = 13024,
    SAY_AGGRO_1                  = 13086,
    SAY_AGGRO_2                  = 13087,
    SAY_AGGRO_3                  = 13088,
    SAY_SLAY                     = 13096,
    SAY_DEATH                    = 13089,
    EMOTE_TESLA_BREAK_LINK       = 12156,
    EMOTE_TESLA_OVERLOAD         = 12178,

    SPELL_THADDIUS_SPAWN         = 28160,
    SPELL_THADDIUS_VISUAL        = 28136,
    SPELL_BALL_LIGHTNING         = 28299,
    SPELL_CHAIN_LIGHTNING        = 28167,
    SPELL_POLARITY_SHIFT         = 28089,
    SPELL_POSITIVE_CHARGE_DAMAGE = 28062,
    SPELL_NEGATIVE_CHARGE_DAMAGE = 28085,
    SPELL_BERSERK                = 27680,

    SPELL_WAR_STOMP              = 28125,
    SPELL_MAGNETIC_PULL          = 28337,
    SPELL_STATIC_FIELD           = 28135,
    SPELL_POWER_SURGE            = 28134,

    SPELL_STALAGG_CHAIN          = 28096,
    SPELL_FEUGEN_CHAIN           = 28111,
    SPELL_STALAGG_TESLA_PASSIVE  = 28097,
    SPELL_FEUGEN_TESLA_PASSIVE   = 28109,
    SPELL_TESLA_SHOCK            = 28099,
    SPELL_SHOCK_OVERLOAD         = 28159,

    WMO_NAXXRAMAS                = 4489,
    WMO_THADDIUS_ROOM            = 20076,
};

constexpr auto AddReviveWindow = 5s;
constexpr auto CoilOverloadDelay = 12s;
constexpr auto ThaddiusAwakenDelay = 15s;
constexpr auto MagneticPullInterval = 21s;
constexpr float TeslaLinkRange = 60.0f;
constexpr uint32 ThaddiusAdds[] = {NPC_STALAGG, NPC_FEUGEN};

bool IsLivingRaidPlayer(Unit const& unit)
{
    return unit.IsPlayer() && unit.IsAlive() && !static_cast<Player const&>(unit).IsGameMaster();
}

bool IsThaddiusRoomPlayer(Unit const& unit)
{
    if (!IsLivingRaidPlayer(unit))
        return false;

    float const x = unit.GetPositionX();
    float const y = unit.GetPositionY();
    float const z = unit.GetPositionZ();
    if (z < 288.0f || z > 340.0f || x < 3363.0f || x > 3565.0f || y < -3077.0f || y > -2875.0f)
        return false;

    uint32 flags;
    int32 adt, root, group;
    if (unit.GetMap()->GetTerrain()->GetAreaInfo(x, y, z, flags, adt, root, group))
        return root == WMO_NAXXRAMAS && group == WMO_THADDIUS_ROOM;

    // Keep both platforms and the lower floor inside the encounter when WMO data are unavailable.
    // The entrance separating this room from the corridor sits on x + y = 404.35.
    return x + y > 404.35f;
}

std::vector<Player*> GetThaddiusRoomPlayers(Map const& map)
{
    std::vector<Player*> players;
    for (auto const& reference : map.GetPlayers())
        if (Player* player = reference.getSource(); player && IsThaddiusRoomPlayer(*player))
            players.push_back(player);
    return players;
}

Player* FindNearestPlayer(Creature const& creature, std::vector<Player*> const& players)
{
    auto nearest = std::min_element(players.begin(), players.end(), [&creature](Player const* left, Player const* right)
    {
        return creature.GetDistance(left) < creature.GetDistance(right);
    });
    return nearest == players.end() ? nullptr : *nearest;
}
} // namespace

enum class ThaddiusPhase
{
    Dormant,
    Adds,
    Awakening,
    Active,
};

enum ThaddiusActions
{
    THADDIUS_BERSERK,
    THADDIUS_POLARITY_SHIFT,
    THADDIUS_CHAIN_LIGHTNING,
    THADDIUS_BALL_LIGHTNING,
    THADDIUS_ACTION_MAX,

    THADDIUS_CHECK_RAID,
    THADDIUS_REVIVE_ADD,
    THADDIUS_MAGNETIC_PULL,
    THADDIUS_OVERLOAD_COILS,
    THADDIUS_AWAKEN,
};

struct boss_thaddiusAI : public BossAI
{
    explicit boss_thaddiusAI(Creature* creature) : BossAI(creature, THADDIUS_ACTION_MAX),
        m_instance(dynamic_cast<instance_naxxramas*>(creature->GetInstanceData()))
    {
        SetDataType(TYPE_THADDIUS);
        AddOnAggroText(SAY_AGGRO_1, SAY_AGGRO_2, SAY_AGGRO_3);
        AddOnKillText(SAY_SLAY);
        AddOnDeathText(SAY_DEATH);
        AddCombatAction(THADDIUS_BERSERK, true);
        AddCombatAction(THADDIUS_POLARITY_SHIFT, true);
        AddCombatAction(THADDIUS_CHAIN_LIGHTNING, true);
        AddCombatAction(THADDIUS_BALL_LIGHTNING, true);
        AddCustomAction(THADDIUS_CHECK_RAID, true, [this] { CheckRaidAndCoils(); });
        AddCustomAction(THADDIUS_REVIVE_ADD, true, [this] { ReviveFirstAdd(); });
        AddCustomAction(THADDIUS_MAGNETIC_PULL, true, [this] { HandleMagneticPull(); });
        AddCustomAction(THADDIUS_OVERLOAD_COILS, true, [this] { OverloadCoils(); });
        AddCustomAction(THADDIUS_AWAKEN, true, [this] { Awaken(); });
    }

    void Reset() override
    {
        BossAI::Reset();
        // Keep the old database timers from running alongside the encounter timers.
        m_creature->SetSpellList(0);
        CancelTimers();
        m_phase = ThaddiusPhase::Dormant;
        m_playedOverloadVisual = false;
        m_brokenLinks.clear();

        m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
        m_creature->SetImmuneToPlayer(true);
        m_creature->SetCanEnterCombat(false);
        SetCombatScriptStatus(true);
        DoCastSpellIfCan(nullptr, SPELL_THADDIUS_SPAWN, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);

        if (m_instance && m_instance->GetData(TYPE_THADDIUS) != DONE)
            ResetTimer(THADDIUS_CHECK_RAID, 1s);
    }

    void UpdateAI(uint32 diff) override
    {
        if (m_phase == ThaddiusPhase::Active)
            BossAI::UpdateAI(diff);
        else
            UpdateTimers(diff, false);
    }

    void DamageTaken(Unit*, uint32& damage, DamageEffectType, SpellEntry const*) override
    {
        if (m_phase != ThaddiusPhase::Active)
            damage = 0;
    }

    void Aggro(Unit* who) override
    {
        if (IsMainPhase())
            BossAI::Aggro(who);
    }

    void EnterEvadeMode() override
    {
        ResetEncounter();
    }

    void JustDied(Unit* killer) override
    {
        if (!IsMainPhase())
            return;

        CancelTimers();
        BossAI::JustDied(killer);
        m_phase = ThaddiusPhase::Dormant;

        for (uint32 entry : ThaddiusAdds)
            if (Creature* add = GetAdd(entry))
                add->ForcedDespawn();
    }

    bool StartAddPhase(Creature const& pulledAdd);
    void AddDefeated(Creature& add);

    void ResetEncounter()
    {
        if (!IsEncounterInProgress())
            return;

        bool const wasActive = m_phase == ThaddiusPhase::Active;
        CancelTimers();
        m_phase = ThaddiusPhase::Dormant;
        m_instance->SetData(TYPE_THADDIUS, FAIL);

        if (wasActive)
            BossAI::EnterEvadeMode();
        else
            Reset();
    }

    bool IsAddPhase() const { return m_phase == ThaddiusPhase::Adds && IsEncounterInProgress(); }
    bool IsMainPhase() const { return m_phase == ThaddiusPhase::Active && IsEncounterInProgress(); }

    void HandleOverloadHit(Unit const& caster)
    {
        if (m_phase != ThaddiusPhase::Awakening || !IsEncounterInProgress() || m_playedOverloadVisual)
            return;

        for (uint32 entry : ThaddiusAdds)
            if (Creature* coil = m_instance->GetThaddiusCoil(entry); coil == &caster)
            {
                PlayOverloadVisual();
                break;
            }
    }

    void ExecuteAction(uint32 action) override
    {
        if (!IsMainPhase())
            return;

        switch (action)
        {
            case THADDIUS_BERSERK:
                if (DoCastSpellIfCan(nullptr, SPELL_BERSERK) == CAST_OK)
                    DisableCombatAction(action);
                break;
            case THADDIUS_POLARITY_SHIFT:
                if (DoCastSpellIfCan(nullptr, SPELL_POLARITY_SHIFT) == CAST_OK)
                    ResetCombatAction(action, 30s);
                break;
            case THADDIUS_CHAIN_LIGHTNING:
            {
                auto const players = GetThaddiusRoomPlayers(*m_creature->GetMap());
                if (!players.empty() && DoCastSpellIfCan(players[urand(0, static_cast<uint32>(players.size() - 1))],
                    SPELL_CHAIN_LIGHTNING) == CAST_OK)
                    ResetCombatAction(action, 15s);
                break;
            }
            case THADDIUS_BALL_LIGHTNING:
            {
                auto const players = GetThaddiusRoomPlayers(*m_creature->GetMap());
                bool const playerInMelee = std::any_of(players.begin(), players.end(), [this](Player const* player)
                {
                    return m_creature->CanReachWithMeleeAttack(player);
                });

                if (!players.empty() && !playerInMelee && DoCastSpellIfCan(
                    players[urand(0, static_cast<uint32>(players.size() - 1))], SPELL_BALL_LIGHTNING) == CAST_OK)
                    ResetCombatAction(action, 3s);
                else
                    ResetCombatAction(action, 1s);
                break;
            }
        }
    }

private:
    bool IsEncounterInProgress() const { return m_instance && m_instance->GetData(TYPE_THADDIUS) == IN_PROGRESS; }
    Creature* GetAdd(uint32 entry) const { return m_instance->GetSingleCreatureFromStorage(entry, true); }

    void ReviveFirstAdd();
    void HandleMagneticPull();
    void CheckRaidAndCoils();
    void UpdateCoil(uint32 entry, std::vector<Player*> const& players);

    void CancelTimers()
    {
        DisableTimer(THADDIUS_CHECK_RAID);
        DisableTimer(THADDIUS_REVIVE_ADD);
        DisableTimer(THADDIUS_MAGNETIC_PULL);
        DisableTimer(THADDIUS_OVERLOAD_COILS);
        DisableTimer(THADDIUS_AWAKEN);
        DisableCombatAction(THADDIUS_BERSERK);
        DisableCombatAction(THADDIUS_POLARITY_SHIFT);
        DisableCombatAction(THADDIUS_CHAIN_LIGHTNING);
        DisableCombatAction(THADDIUS_BALL_LIGHTNING);
        m_firstFallen = ObjectGuid();
    }

    void OverloadCoils()
    {
        if (m_phase != ThaddiusPhase::Awakening || !IsEncounterInProgress())
            return;

        for (uint32 entry : ThaddiusAdds)
        {
            if (Creature* add = GetAdd(entry))
                add->RemoveAurasDueToSpell(entry == NPC_STALAGG ? SPELL_STALAGG_CHAIN : SPELL_FEUGEN_CHAIN);

            if (Creature* coil = m_instance->GetThaddiusCoil(entry))
            {
                coil->InterruptNonMeleeSpells(false);
                DoBroadcastText(EMOTE_TESLA_OVERLOAD, coil);
                coil->CastSpell(m_creature, SPELL_SHOCK_OVERLOAD, TRIGGERED_OLD_TRIGGERED);
            }
        }
    }

    void PlayOverloadVisual()
    {
        m_playedOverloadVisual = true;
        m_creature->CastSpell(nullptr, SPELL_THADDIUS_VISUAL, TRIGGERED_OLD_TRIGGERED);
    }

    void Awaken()
    {
        if (m_phase != ThaddiusPhase::Awakening || !IsEncounterInProgress())
            return;

        auto const players = GetThaddiusRoomPlayers(*m_creature->GetMap());
        if (players.empty())
        {
            ResetEncounter();
            return;
        }

        if (!m_playedOverloadVisual)
            PlayOverloadVisual();
        m_phase = ThaddiusPhase::Active;
        m_instance->SetThaddiusCoilsOverloaded(true);
        m_creature->RemoveAurasDueToSpell(SPELL_THADDIUS_SPAWN);
        m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
        m_creature->SetImmuneToPlayer(false);
        m_creature->SetCanEnterCombat(true);
        SetCombatScriptStatus(false);

        ResetCombatAction(THADDIUS_BERSERK, 5min);
        ResetCombatAction(THADDIUS_POLARITY_SHIFT, 15s);
        ResetCombatAction(THADDIUS_CHAIN_LIGHTNING, 8s);
        ResetCombatAction(THADDIUS_BALL_LIGHTNING, 3s);

        AttackStart(FindNearestPlayer(*m_creature, players));
        for (Player* player : players)
            m_creature->EngageInCombatWith(player);
    }

    instance_naxxramas* const m_instance;
    ThaddiusPhase m_phase = ThaddiusPhase::Dormant;
    ObjectGuid m_firstFallen;
    TimePoint m_reviveAt{};
    GuidSet m_brokenLinks;
    bool m_playedOverloadVisual = false;
};

static boss_thaddiusAI* GetThaddiusAI(Unit const& unit)
{
    auto* instance = dynamic_cast<instance_naxxramas*>(unit.GetInstanceData());
    if (Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_THADDIUS, true) : nullptr)
        return dynamic_cast<boss_thaddiusAI*>(boss->AI());
    return nullptr;
}

enum ThaddiusAddActions
{
    THADDIUS_ADD_STOMP,
    THADDIUS_ADD_SPECIAL,
    THADDIUS_ADD_ACTION_MAX,
};

struct boss_thaddiusAddAI : public BossAI
{
    explicit boss_thaddiusAddAI(Creature* creature) : BossAI(creature, THADDIUS_ADD_ACTION_MAX),
        m_isStalagg(creature->GetEntry() == NPC_STALAGG)
    {
        AddOnAggroText(m_isStalagg ? SAY_STAL_AGGRO : SAY_FEUG_AGGRO);
        AddOnKillText(m_isStalagg ? SAY_STAL_SLAY : SAY_FEUG_SLAY);
        AddCombatAction(THADDIUS_ADD_STOMP, 8s, 10s);
        if (m_isStalagg)
            AddCombatAction(THADDIUS_ADD_SPECIAL, 10s, 15s);
        else
            AddCombatAction(THADDIUS_ADD_SPECIAL, 6s);
    }

    void Reset() override
    {
        BossAI::Reset();
        m_creature->SetSpellList(0);
        m_defeated = false;
        m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
        m_creature->SetImmuneToPlayer(false);
        m_creature->SetHealth(m_creature->GetMaxHealth());
        m_creature->SetStandState(UNIT_STAND_STATE_STAND);
        SetDeathPrevention(true);
        SetCombatScriptStatus(false);
        SetCombatMovement(true);
    }

    void Aggro(Unit* who) override
    {
        if (auto* boss = GetThaddiusAI(*m_creature); boss && boss->StartAddPhase(*m_creature))
            BossAI::Aggro(who);
    }

    void EnterEvadeMode() override
    {
        if (auto* boss = GetThaddiusAI(*m_creature); boss && boss->IsAddPhase())
            boss->ResetEncounter();
        else if (!m_defeated)
            CombatAI::EnterEvadeMode();
    }

    void DamageTaken(Unit*, uint32& damage, DamageEffectType, SpellEntry const*) override
    {
        if (m_defeated)
            damage = 0;
    }

    void JustPreventedDeath(Unit*) override
    {
        auto* boss = GetThaddiusAI(*m_creature);
        if (!boss || !boss->IsAddPhase() || m_defeated)
            return;

        m_defeated = true;
        m_creature->InterruptNonMeleeSpells(false);
        m_creature->SetHealth(1);
        m_creature->StopMoving();
        m_creature->AttackStop();
        m_creature->SetTarget(nullptr);
        m_creature->ClearComboPointHolders();
        m_creature->RemoveAllAurasOnDeath();
        m_creature->ModifyAuraState(AURA_STATE_HEALTHLESS_20_PERCENT, false);
        m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
        m_creature->SetImmuneToPlayer(true);
        m_creature->ClearAllReactives();
        m_creature->GetMotionMaster()->Clear();
        m_creature->GetMotionMaster()->MoveIdle();
        m_creature->SetStandState(UNIT_STAND_STATE_DEAD);
        SetCombatScriptStatus(true);
        SetCombatMovement(false);

        DoBroadcastText(m_isStalagg ? SAY_STAL_DEATH : SAY_FEUG_DEATH, m_creature);
        boss->AddDefeated(*m_creature);
    }

    void Revive()
    {
        m_creature->getThreatManager().modifyAllThreatPercent(-100);
        Reset();
        if (Player* nearest = FindNearestPlayer(*m_creature, GetThaddiusRoomPlayers(*m_creature->GetMap())))
            AttackStart(nearest);
    }

    void ExecuteAction(uint32 action) override
    {
        auto* boss = GetThaddiusAI(*m_creature);
        if (!boss || !boss->IsAddPhase() || m_defeated)
            return;

        switch (action)
        {
            case THADDIUS_ADD_STOMP:
                if (DoCastSpellIfCan(nullptr, SPELL_WAR_STOMP) == CAST_OK)
                    ResetCombatAction(action, RandomTimer(8s, 10s));
                break;
            case THADDIUS_ADD_SPECIAL:
                if (DoCastSpellIfCan(nullptr, m_isStalagg ? SPELL_POWER_SURGE : SPELL_STATIC_FIELD) == CAST_OK)
                    ResetCombatAction(action, m_isStalagg ? RandomTimer(10s, 15s) : 6s);
                break;
        }
    }

    bool IsDefeated() const { return m_defeated; }

private:
    bool const m_isStalagg;
    bool m_defeated = false;
};

bool boss_thaddiusAI::StartAddPhase(Creature const& pulledAdd)
{
    if (IsAddPhase())
        return true;

    if (m_phase != ThaddiusPhase::Dormant || !m_instance || IsReturningHome() ||
        m_instance->GetData(TYPE_THADDIUS) == DONE)
        return false;

    Creature* other = GetAdd(pulledAdd.GetEntry() == NPC_STALAGG ? NPC_FEUGEN : NPC_STALAGG);
    if (!other || !other->IsAlive() || !other->AI())
        return false;

    m_phase = ThaddiusPhase::Adds;
    m_instance->SetData(TYPE_THADDIUS, IN_PROGRESS);
    ResetTimer(THADDIUS_MAGNETIC_PULL, MagneticPullInterval);

    if (!other->IsInCombat())
        if (Player* nearest = FindNearestPlayer(*other, GetThaddiusRoomPlayers(*m_creature->GetMap())))
            other->AI()->AttackStart(nearest);

    return true;
}

void boss_thaddiusAI::AddDefeated(Creature& add)
{
    if (!IsAddPhase())
        return;

    auto const now = m_creature->GetMap()->GetCurrentClockTime();
    if (m_firstFallen && now >= m_reviveAt)
        ReviveFirstAdd();

    if (!m_firstFallen)
    {
        m_firstFallen = add.GetObjectGuid();
        m_reviveAt = now + AddReviveWindow;
        ResetTimer(THADDIUS_REVIVE_ADD, AddReviveWindow);
        return;
    }

    if (m_firstFallen == add.GetObjectGuid())
        return;

    m_firstFallen = ObjectGuid();
    m_phase = ThaddiusPhase::Awakening;
    DisableTimer(THADDIUS_REVIVE_ADD);
    DisableTimer(THADDIUS_MAGNETIC_PULL);
    ResetTimer(THADDIUS_OVERLOAD_COILS, CoilOverloadDelay);
    ResetTimer(THADDIUS_AWAKEN, ThaddiusAwakenDelay);
}

void boss_thaddiusAI::ReviveFirstAdd()
{
    if (!IsAddPhase() || !m_firstFallen)
        return;

    auto const now = m_creature->GetMap()->GetCurrentClockTime();
    if (now < m_reviveAt)
    {
        ResetTimer(THADDIUS_REVIVE_ADD, std::chrono::ceil<std::chrono::milliseconds>(m_reviveAt - now));
        return;
    }

    Creature* add = m_creature->GetMap()->GetCreature(m_firstFallen);
    m_firstFallen = ObjectGuid();
    DisableTimer(THADDIUS_REVIVE_ADD);
    if (auto* ai = add ? dynamic_cast<boss_thaddiusAddAI*>(add->AI()) : nullptr)
        ai->Revive();
}

void boss_thaddiusAI::HandleMagneticPull()
{
    if (!IsAddPhase())
        return;

    ResetTimer(THADDIUS_MAGNETIC_PULL, MagneticPullInterval);
    Creature* stalagg = GetAdd(NPC_STALAGG);
    Creature* feugen = GetAdd(NPC_FEUGEN);
    auto* stalaggAI = stalagg ? dynamic_cast<boss_thaddiusAddAI*>(stalagg->AI()) : nullptr;
    auto* feugenAI = feugen ? dynamic_cast<boss_thaddiusAddAI*>(feugen->AI()) : nullptr;
    if (!stalaggAI || !feugenAI || !stalagg->IsAlive() || !feugen->IsAlive() ||
        stalaggAI->IsDefeated() || feugenAI->IsDefeated())
        return;

    Unit* stalaggTank = stalagg->GetVictim();
    Unit* feugenTank = feugen->GetVictim();
    if (!stalaggTank || !feugenTank || stalaggTank == feugenTank ||
        !IsThaddiusRoomPlayer(*stalaggTank) || !IsThaddiusRoomPlayer(*feugenTank))
        return;

    SpellEntry const* pull = sSpellTemplate.LookupEntry<SpellEntry>(SPELL_MAGNETIC_PULL);
    if (!pull || !stalagg->CanAttack(feugenTank) || !feugen->CanAttack(stalaggTank) ||
        stalaggTank->IsImmuneToSpell(pull, false, 1, feugen) || feugenTank->IsImmuneToSpell(pull, false, 1, stalagg))
        return;

    // Snapshot both victims before either cast changes their position or either threat list.
    auto const pullToFeugen = feugen->CastSpell(stalaggTank, pull, TRIGGERED_OLD_TRIGGERED);
    auto const pullToStalagg = stalagg->CastSpell(feugenTank, pull, TRIGGERED_OLD_TRIGGERED);
    if (pullToFeugen == SPELL_CAST_OK)
        stalagg->getThreatManager().modifyThreatPercent(stalaggTank, -100);
    if (pullToStalagg == SPELL_CAST_OK)
        feugen->getThreatManager().modifyThreatPercent(feugenTank, -100);
}

void boss_thaddiusAI::CheckRaidAndCoils()
{
    if (!m_instance || m_instance->GetData(TYPE_THADDIUS) == DONE)
        return;

    auto const players = GetThaddiusRoomPlayers(*m_creature->GetMap());
    if (IsEncounterInProgress() && players.empty())
    {
        ResetEncounter();
        return;
    }

    if (IsAddPhase())
        for (uint32 entry : ThaddiusAdds)
            if (Creature* add = GetAdd(entry); !add || !add->IsAlive())
            {
                ResetEncounter();
                return;
            }

    if (m_phase == ThaddiusPhase::Dormant || IsAddPhase())
        for (uint32 entry : ThaddiusAdds)
            UpdateCoil(entry, players);

    ResetTimer(THADDIUS_CHECK_RAID, 1s);
}

void boss_thaddiusAI::UpdateCoil(uint32 entry, std::vector<Player*> const& players)
{
    Creature* add = GetAdd(entry);
    Creature* coil = m_instance->GetThaddiusCoil(entry);
    if (!add || !coil || !coil->IsAlive())
        return;

    auto* addAI = dynamic_cast<boss_thaddiusAddAI*>(add->AI());
    if (!addAI)
        return;

    uint32 const chain = entry == NPC_STALAGG ? SPELL_STALAGG_CHAIN : SPELL_FEUGEN_CHAIN;
    // Older worlds still load the aura that drove the polling spell.
    coil->RemoveAurasDueToSpell(entry == NPC_STALAGG ? SPELL_STALAGG_TESLA_PASSIVE : SPELL_FEUGEN_TESLA_PASSIVE);
    coil->addUnitState(UNIT_STAT_ROOT);
    if (UnitAI* ai = coil->AI())
        ai->SetReactState(REACT_PASSIVE);

    if (!add->IsAlive() || addAI->IsDefeated())
    {
        add->RemoveAurasDueToSpell(chain);
        coil->InterruptNonMeleeSpells(false);
        m_brokenLinks.erase(coil->GetObjectGuid());
        return;
    }

    if (coil->IsWithinDistInMap(add, TeslaLinkRange))
    {
        if (m_brokenLinks.erase(coil->GetObjectGuid()))
            coil->InterruptNonMeleeSpells(false);

        if (!add->HasAura(chain))
            coil->CastSpell(add, chain, TRIGGERED_OLD_TRIGGERED);
        return;
    }

    add->RemoveAurasDueToSpell(chain);
    if (!IsAddPhase() || players.empty())
        return;

    if (m_brokenLinks.insert(coil->GetObjectGuid()).second)
    {
        coil->InterruptNonMeleeSpells(false);
        DoBroadcastText(EMOTE_TESLA_BREAK_LINK, coil);
    }

    if (!coil->IsNonMeleeSpellCasted(false))
        coil->CastSpell(players[urand(0, static_cast<uint32>(players.size() - 1))], SPELL_TESLA_SHOCK, TRIGGERED_NONE);
}

// 28159 - Shock Overload
struct ShockThaddius : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (effIdx == EFFECT_INDEX_0 && target && target->GetEntry() == NPC_THADDIUS)
            if (auto* ai = dynamic_cast<boss_thaddiusAI*>(target->AI()))
                ai->HandleOverloadHit(*spell->GetCaster());
    }
};

// 28089 - Polarity Shift
struct PolarityShift : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex effIdx) const override
    {
        if (effIdx != EFFECT_INDEX_0)
            return true;
        auto const* ai = dynamic_cast<boss_thaddiusAI*>(spell->GetCaster()->AI());
        return ai && ai->IsMainPhase() && IsThaddiusRoomPlayer(*target);
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (effIdx != EFFECT_INDEX_0 || !target || !OnCheckTarget(spell, target, effIdx))
            return;

        target->RemoveAurasDueToSpell(SPELL_THADDIUS_POSITIVE_CHARGE);
        target->RemoveAurasDueToSpell(SPELL_THADDIUS_NEGATIVE_CHARGE);

        // The first pair gets opposite charges. Subsequent players can receive either charge again.
        uint64 const previous = spell->GetScriptValue();
        uint32 charge;
        if (previous == SPELL_THADDIUS_POSITIVE_CHARGE || previous == SPELL_THADDIUS_NEGATIVE_CHARGE)
        {
            charge = previous == SPELL_THADDIUS_POSITIVE_CHARGE ? SPELL_THADDIUS_NEGATIVE_CHARGE : SPELL_THADDIUS_POSITIVE_CHARGE;
            spell->SetScriptValue(1);
        }
        else
        {
            charge = urand(0, 1) ? SPELL_THADDIUS_POSITIVE_CHARGE : SPELL_THADDIUS_NEGATIVE_CHARGE;
            if (!previous)
                spell->SetScriptValue(charge);
        }
        target->CastSpell(target, charge, TRIGGERED_INSTANT_CAST);
    }
};

// 28062 / 28085 - Periodic charge damage, including the native final tick at expiration.
struct ThaddiusChargeDamage : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex effIdx) const override
    {
        if (effIdx != EFFECT_INDEX_0)
            return true;

        uint32 const charge = spell->m_spellInfo->Id == SPELL_POSITIVE_CHARGE_DAMAGE ?
            SPELL_THADDIUS_POSITIVE_CHARGE : SPELL_THADDIUS_NEGATIVE_CHARGE;
        return target != spell->GetCaster() && IsLivingRaidPlayer(*target) && !target->HasAura(charge);
    }
};

// 28059 / 28084 - The positive and negative charge auras.
struct ThaddiusCharge : public AuraScript
{
    void OnApply(Aura* aura, bool apply) const override
    {
        if (!apply && aura->GetEffIndex() == EFFECT_INDEX_1)
            aura->GetTarget()->RemoveAurasDueToSpell(GetDamageBuff(aura->GetId()));
    }

    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData&) const override
    {
        Unit* target = aura->GetTarget();
        if (!IsLivingRaidPlayer(*target))
            return;

        bool const positive = aura->GetId() == SPELL_THADDIUS_POSITIVE_CHARGE;
        SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(
            positive ? SPELL_POSITIVE_CHARGE_DAMAGE : SPELL_NEGATIVE_CHARGE_DAMAGE);
        if (!damage)
            return;

        float const range = GetSpellRadius(sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[EFFECT_INDEX_0]));
        PlayerList neighbours;
        GetPlayerListWithEntryInWorld(neighbours, target, range);
        auto const count = std::count_if(neighbours.begin(), neighbours.end(), [target, aura](Player const* player)
        {
            return target != player && IsLivingRaidPlayer(*player) && player->HasAura(aura->GetId());
        });

        uint32 const buff = GetDamageBuff(aura->GetId());
        if (!count)
        {
            target->RemoveAurasDueToSpell(buff);
            return;
        }

        SpellAuraHolder* holder = target->GetSpellAuraHolder(buff, target->GetObjectGuid());
        if (!holder)
        {
            target->CastSpell(target, buff, TRIGGERED_OLD_TRIGGERED);
            holder = target->GetSpellAuraHolder(buff, target->GetObjectGuid());
        }
        if (holder && holder->GetStackAmount() != count)
            holder->SetStackAmount(static_cast<uint32>(count), target);
    }

private:
    static uint32 GetDamageBuff(uint32 charge)
    {
        return charge == SPELL_THADDIUS_POSITIVE_CHARGE ?
            SPELL_THADDIUS_POSITIVE_CHARGE_BUFF : SPELL_THADDIUS_NEGATIVE_CHARGE_BUFF;
    }
};

void AddSC_boss_thaddius()
{
    Script* script = new Script;
    script->Name = "boss_thaddius";
    script->GetAI = &GetNewAIInstance<boss_thaddiusAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "boss_stalagg";
    script->GetAI = &GetNewAIInstance<boss_thaddiusAddAI>;
    script->RegisterSelf();

    script = new Script;
    script->Name = "boss_feugen";
    script->GetAI = &GetNewAIInstance<boss_thaddiusAddAI>;
    script->RegisterSelf();

    RegisterSpellScript<ShockThaddius>("spell_shock_thaddius");
    RegisterSpellScript<PolarityShift>("spell_thaddius_polarity_shift");
    RegisterSpellScript<ThaddiusChargeDamage>("spell_thaddius_charge_damage");
    RegisterSpellScript<ThaddiusCharge>("spell_thaddius_charge_buff");
}
