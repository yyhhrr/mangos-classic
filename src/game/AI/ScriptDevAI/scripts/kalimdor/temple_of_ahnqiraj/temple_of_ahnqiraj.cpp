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
SDName: Instance_Temple_of_Ahnqiraj
SD%Complete: 80
SDComment: C'thun whisperings spells NYI.
SDCategory: Temple of Ahn'Qiraj
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "temple_of_ahnqiraj.h"
#include "Globals/ObjectMgr.h"
#include "Maps/MapPersistentStateMgr.h"
#include "Maps/SpawnManager.h"
#include "Spells/SpellAuras.h"

namespace
{
constexpr uint32 SARTURA_SPAWN_GROUP = 5310010;
constexpr uint32 FIRST_CHAMPION_GROUP = 5310000;
constexpr uint32 LAST_CHAMPION_GROUP = 5310007;
constexpr uint32 FIRST_SENTINEL_GROUP = 5310022;
constexpr uint32 SECOND_SENTINEL_GROUP = 5310023;
constexpr uint32 CONDITION_CTHUN_GRASPS = 5310024;
constexpr uint32 NPC_VEKNISS_SOLDIER = 15229;
constexpr uint32 NPC_VEKNISS_DRONE = 15300;
constexpr uint32 NPC_QIRAJI_MINDSLAYER = 15246;
constexpr uint32 NPC_QIRAJI_SLAYER = 15250;
constexpr uint32 NPC_QIRAJI_CHAMPION = 15252;
constexpr uint32 NPC_ANUBISATH_SENTINEL = 15264;
constexpr uint32 SPELL_CHAMPION_VENGEANCE = 25164;
constexpr uint32 twinEntries[] = { NPC_VEKNILASH, NPC_VEKLOR };
constexpr float OURO_ROOM_RADIUS = 100.0f;
constexpr float OURO_ROOM_HEIGHT = 14.0f;
constexpr uint32 cthunEntries[] = { NPC_CTHUN, NPC_EYE_OF_CTHUN };
constexpr float CTHUN_ROOM_RADIUS = 100.0f;
constexpr float CTHUN_ROOM_HEIGHT = 25.0f;
constexpr float CTHUN_EXIT_X = -8576.06f;
constexpr float CTHUN_EXIT_Y = 1985.8359f;
constexpr float CTHUN_EXIT_Z = 100.22033f;
constexpr uint32 SPELL_PORT_OUT_STOMACH_EFFECT = 26648;

bool IsInsideCthunStomach(Player const& player)
{
    // The stomach is underneath the encounter, with its entrance and platforms on the lower level.
    return player.GetPositionZ() < -10.0f &&
        player.GetPositionX() > -8610.0f && player.GetPositionX() < -8500.0f &&
        player.GetPositionY() > 1940.0f && player.GetPositionY() < 2080.0f;
}

uint32 OtherEmperor(uint32 entry)
{
    return entry == NPC_VEKLOR ? NPC_VEKNILASH : NPC_VEKLOR;
}

uint32 TwinHealthAtScale(uint64 health, uint32 scale)
{
    return uint32((health + scale - 1) / scale);
}

CreatureGroup* GetSarturaGroup(Map& map)
{
    SpawnGroup* group = map.GetSpawnManager().GetSpawnGroup(SARTURA_SPAWN_GROUP);
    return group ? group->GetCreatureGroup() : nullptr;
}

bool IsSarturaGroupMember(Creature const& creature)
{
    CreatureGroup const* group = creature.GetCreatureGroup();
    return group && group->GetGroupEntry().Id == SARTURA_SPAWN_GROUP;
}
}

bool IsInSarturaRoom(float x, float y, float z)
{
    // Include the east approach through area trigger 4052, up to the next pack's corridor.
    return x >= -8385.0f && x <= -8170.0f && y >= 1560.0f && y <= 1780.0f && z >= -55.0f && z <= 10.0f;
}

static const DialogueEntry aIntroDialogue[] =
{
    {EMOTE_EYE_INTRO,       NPC_MASTERS_EYE, 2000},
    {STAND_EMPERORS_INTRO,  0,               6000},
    {SAY_EMPERORS_INTRO_1,  NPC_VEKLOR,      6000},
    {SAY_EMPERORS_INTRO_2,  NPC_VEKNILASH,   8000},
    {SAY_EMPERORS_INTRO_3,  NPC_VEKLOR,      3000},
    {SAY_EMPERORS_INTRO_4,  NPC_VEKNILASH,   3000},
    {SAY_EMPERORS_INTRO_5,  NPC_VEKLOR,      1000},
    {SAY_EMPERORS_INTRO_6,  NPC_VEKNILASH,   0},
    {0, 0, 0}
};

instance_temple_of_ahnqiraj::instance_temple_of_ahnqiraj(Map* map) : ScriptedInstance(map), DialogueHelper(aIntroDialogue),
    m_uiCthunWhisperTimer(90000),
    m_uiSkeramProphecyTimer(5 * MINUTE * IN_MILLISECONDS)
{
    Initialize();
};

void instance_temple_of_ahnqiraj::Initialize()
{
    memset(&m_encounter, 0, sizeof(m_encounter));

    InitializeDialogueHelper(this);
}

bool instance_temple_of_ahnqiraj::IsEncounterInProgress() const
{
    if (GetData(TYPE_SARTURA) == FAIL || GetData(TYPE_TWINS) == FAIL)
        return true;

    for (uint32 i : m_encounter)
    {
        if (i == IN_PROGRESS)
            return true;
    }

    return false;
}

bool instance_temple_of_ahnqiraj::CanSpawnCreatureGroup(uint32 groupId) const
{
    if (groupId == FIRST_SENTINEL_GROUP || groupId == SECOND_SENTINEL_GROUP)
        return GetData(TYPE_SKERAM) != DONE;

    return groupId != SARTURA_SPAWN_GROUP || GetData(TYPE_SARTURA) == NOT_STARTED;
}

bool instance_temple_of_ahnqiraj::CheckConditionCriteriaMeet(Player const* player, uint32 criterion, WorldObject const* source, uint32 sourceType) const
{
    if (criterion == CONDITION_CTHUN_GRASPS)
        return GetData(TYPE_CTHUN) != DONE;

    return ScriptedInstance::CheckConditionCriteriaMeet(player, criterion, source, sourceType);
}

void instance_temple_of_ahnqiraj::OnPlayerEnter(Player* player)
{
    RestoreLinkedBossRespawns();

    if (!m_sarturaRespawnsRestored)
    {
        m_sarturaRespawnsRestored = true;
        // An interrupted attempt can leave guard timers even when the saved state is NOT_STARTED.
        if (GetData(TYPE_SARTURA) == NOT_STARTED)
            if (CreatureGroup* group = GetSarturaGroup(*instance))
                group->ClearRespawnTimes();
    }

    if (!IsInsideCthunStomach(*player))
    {
        player->RemoveAurasDueToSpell(SPELL_DIGESTIVE_ACID);
        return;
    }

    if (GetData(TYPE_CTHUN) != IN_PROGRESS || m_cthunPhase == CthunPhase::Eye || m_cthunPhase == CthunPhase::Transition)
        ReleaseCthunStomachPlayer(*player, false);
}

void instance_temple_of_ahnqiraj::OnPlayerLeave(Player* player)
{
    player->RemoveAurasDueToSpell(SPELL_SUMMON_MOUTH_TENTACLE);
    player->RemoveAurasDueToSpell(SPELL_DIGESTIVE_ACID);
    m_cthunStomachPlayers.erase(player->GetObjectGuid());
    m_cthunExitLaunches.erase(player->GetObjectGuid());

    // Remove any aura related to Temple of Ahn'Qiraj specific mounts
    for (uint32 aura : qiraji_mount_auras)
    {
        if (player->HasAura(aura))
        {
            player->RemoveAurasDueToSpell(aura);
            return;
        }
    }
}

void instance_temple_of_ahnqiraj::JustDidDialogueStep(int32 entry)
{
    switch (entry)
    {
        case EMOTE_EYE_INTRO:
        {
            // Despawn the Eye of C'Thun
            if (Creature* eye = GetSingleCreatureFromStorage(NPC_MASTERS_EYE))
                eye->ForcedDespawn(6000);
            break;
        }
        case STAND_EMPERORS_INTRO:
        {
            // Make the Twin Emperors stand
            if (Creature* veklor = GetSingleCreatureFromStorage(NPC_VEKLOR))
                veklor->SetStandState(UNIT_STAND_STATE_STAND);
            if (Creature* veknilash = GetSingleCreatureFromStorage(NPC_VEKNILASH))
                veknilash->SetStandState(UNIT_STAND_STATE_STAND);
            break;
        }
        case SAY_EMPERORS_INTRO_6:
            // Save the event for the rest of the instance life span
            SetData(TYPE_TWINS_INTRO, DONE);
            break;
        default:
            break;
    }
}

void instance_temple_of_ahnqiraj::DoHandleTempleAreaTrigger(uint32 triggerId, Player* player)
{
    if (triggerId == AREATRIGGER_TWIN_EMPERORS && GetData(TYPE_TWINS_INTRO) == NOT_STARTED)
    {
        // Make the Eye of C'Thun face the incoming player and start the dialogue
        StartNextDialogueText(EMOTE_EYE_INTRO);
        SetData(TYPE_TWINS_INTRO, IN_PROGRESS);
        if (Creature* eye = GetSingleCreatureFromStorage(NPC_MASTERS_EYE))
            eye->SetFacingToObject(player);
    }
    else if (triggerId == AREATRIGGER_SARTURA)
    {
        if (GetData(TYPE_SARTURA) == NOT_STARTED)
        {
            if (Creature* sartura = GetSingleCreatureFromStorage(NPC_SARTURA))
                sartura->SetInCombatWithZone();
        }
    }
}

void instance_temple_of_ahnqiraj::OnCreatureEnterCombat(Creature* creature)
{
    if (GetData(TYPE_SARTURA) == NOT_STARTED && IsSarturaGroupMember(*creature))
        SetData(TYPE_SARTURA, IN_PROGRESS);
}

void instance_temple_of_ahnqiraj::OnCreatureEvade(Creature* creature)
{
    if (creature->GetEntry() == NPC_ANUBISATH_SENTINEL)
        if (CreatureGroup const* group = creature->GetCreatureGroup())
            m_sentinelResets.insert(group->GetGroupEntry().Id);

    if (GetData(TYPE_SARTURA) == IN_PROGRESS && IsSarturaGroupMember(*creature))
        SetData(TYPE_SARTURA, FAIL);

    if ((creature->GetEntry() == NPC_VEKLOR || creature->GetEntry() == NPC_VEKNILASH) &&
        GetData(TYPE_TWINS) == IN_PROGRESS)
        SetData(TYPE_TWINS, FAIL);
}

void instance_temple_of_ahnqiraj::OnCreatureDeath(Creature* creature)
{
    switch (creature->GetEntry())
    {
        case NPC_QIRAJI_MINDSLAYER:
        case NPC_QIRAJI_SLAYER:
            HandleQirajiEscortDeath(*creature);
            break;
        case NPC_OURO:
            if (creature->GetObjectGuid() == m_ouroBoss && GetData(TYPE_OURO) == IN_PROGRESS)
                SetData(TYPE_OURO, DONE);
            break;
        case NPC_VEKNILASH:
        case NPC_VEKLOR:
            if (Creature* brother = GetSingleCreatureFromStorage(OtherEmperor(creature->GetEntry()), true))
                if (!brother->IsAlive())
                    SetData(TYPE_TWINS, DONE);
            break;
        case NPC_SARTURA:
            if (IsSarturaGroupMember(*creature))
                SetData(TYPE_SARTURA, DONE);
            break;
        case NPC_KRI:
        case NPC_YAUJ:
        case NPC_VEM:
            if (GetData(TYPE_BUG_TRIO) != IN_PROGRESS || !m_bugTrioDeaths.insert(creature->GetEntry()).second)
                break;

            if (m_bugTrioDeaths.size() == std::size(bugTrioEntries))
            {
                SetData(TYPE_BUG_TRIO, DONE);
                break;
            }

            for (uint32 entry : bugTrioEntries)
            {
                if (m_bugTrioDeaths.count(entry))
                    continue;
                if (Creature* survivor = GetSingleCreatureFromStorage(entry, true))
                    if (survivor->IsAlive() && survivor->AI())
                        survivor->AI()->SendAIEvent(AI_EVENT_CUSTOM_A, creature, survivor);
            }
            break;
        case NPC_CLAW_TENTACLE:
        case NPC_EYE_TENTACLE:
            if (Creature* portal = GetClosestCreatureWithEntry(creature, NPC_TENTACLE_PORTAL, 5.0f))
                portal->ForcedDespawn();
        break;
        case NPC_GIANT_CLAW_TENTACLE:
        case NPC_GIANT_EYE_TENTACLE:
            if (Creature* portal = GetClosestCreatureWithEntry(creature, NPC_GIANT_TENTACLE_PORTAL, 5.0f))
                portal->ForcedDespawn();
        break;
    }
}

void instance_temple_of_ahnqiraj::HandleQirajiEscortDeath(Creature const& escort)
{
    SpawnGroupEntry const* group = instance->GetMapDataContainer().GetSpawnGroupByGuid(escort.GetDbGuid(), TYPEID_UNIT);
    if (!group || group->Id < FIRST_CHAMPION_GROUP || group->Id > LAST_CHAMPION_GROUP)
        return;

    time_t const now = time(nullptr);
    Creature* champion = nullptr;
    for (SpawnGroupDbGuids const& member : group->DbGuids)
    {
        if (member.DbGuid == escort.GetDbGuid())
            continue;

        Creature* creature = instance->GetCreature(member.DbGuid);
        if (member.OwnEntry == NPC_QIRAJI_CHAMPION)
            champion = creature;
        else if (creature ? creature->IsAlive() : instance->GetPersistentState()->GetCreatureRespawnTime(member.DbGuid) <= now)
            return;
    }

    if (champion && champion->IsAlive() && champion->IsInCombat() && !champion->HasAura(SPELL_CHAMPION_VENGEANCE))
        champion->CastSpell(champion, SPELL_CHAMPION_VENGEANCE, TRIGGERED_OLD_TRIGGERED);
}

void instance_temple_of_ahnqiraj::OnCreatureDespawn(Creature* creature)
{
    ObjectGuid const guid = creature->GetObjectGuid();
    if (guid == m_ouroBoss)
    {
        m_ouroBoss.Clear();
        if (GetData(TYPE_OURO) == IN_PROGRESS)
            SetData(TYPE_OURO, FAIL);
    }
    m_ouroSummons.erase(guid);
    m_cthunSummons.erase(guid);
    if (GetData(TYPE_CTHUN) == IN_PROGRESS &&
        ((creature->GetEntry() == NPC_EYE_OF_CTHUN && m_cthunPhase == CthunPhase::Eye) || creature->GetEntry() == NPC_CTHUN))
        SetData(TYPE_CTHUN, FAIL);
}

void instance_temple_of_ahnqiraj::OnCreatureCreate(Creature* creature)
{
    switch (creature->GetEntry())
    {
        case NPC_VEKLOR:
        case NPC_VEKNILASH:
            if (creature->HasStaticDBSpawnData())
                RestoreLinkedBossRespawns();
            if (GetData(TYPE_TWINS_INTRO) != DONE)
                creature->SetStandState(UNIT_STAND_STATE_KNEEL);
            m_npcEntryGuidStore[creature->GetEntry()] = creature->GetObjectGuid();
            break;
        case NPC_SKERAM:
            // Images share Skeram's entry and must never replace the boss GUID.
            if (creature->GetSpawnerGuid().IsEmpty())
                m_npcEntryGuidStore[NPC_SKERAM] = creature->GetObjectGuid();
            break;
        case NPC_VISCIDUS:
            m_npcEntryGuidStore[NPC_VISCIDUS] = creature->GetObjectGuid();
            RestoreDefeatedBossRespawn(*creature, TYPE_VISCIDUS);
            break;
        case NPC_FANKRISS:
            RestoreDefeatedBossRespawn(*creature, TYPE_FANKRISS);
            break;
        case NPC_VEKNISS_SOLDIER:
        case NPC_VEKNISS_DRONE:
            if (creature->HasStaticDBSpawnData())
                RestoreLinkedBossRespawns();
            break;
        case NPC_HUHURAN:
            RestoreDefeatedBossRespawn(*creature, TYPE_HUHURAN);
            break;
        case NPC_KRI:
        case NPC_YAUJ:
        case NPC_VEM:
            if (creature->HasStaticDBSpawnData())
                RestoreLinkedBossRespawns();
            [[fallthrough]];
        case NPC_SARTURA:
        case NPC_MASTERS_EYE:
            m_npcEntryGuidStore[creature->GetEntry()] = creature->GetObjectGuid();
            break;
        case NPC_OURO_SPAWNER:
            if (creature->HasStaticDBSpawnData())
                RestoreLinkedBossRespawns();
            m_npcEntryGuidStore[NPC_OURO_SPAWNER] = creature->GetObjectGuid();
            break;
        case NPC_OURO:
            if (GetData(TYPE_OURO) == IN_PROGRESS && !m_ouroBoss)
                m_ouroBoss = creature->GetObjectGuid();
            break;
        case NPC_OURO_DIRT_MOUND:
        case NPC_OURO_SCARAB:
            if (GetData(TYPE_OURO) == IN_PROGRESS && creature->IsTemporarySummon())
                m_ouroSummons.insert(creature->GetObjectGuid());
            break;
        case NPC_POISON_CLOUD:
        case NPC_YAUJ_BROOD:
            if (GetData(TYPE_BUG_TRIO) == IN_PROGRESS)
                m_bugTrioSpawns.push_back(creature->GetObjectGuid());
            break;
        case NPC_EYE_OF_CTHUN:
        case NPC_CTHUN:
            if (creature->HasStaticDBSpawnData())
            {
                m_cthunSpawnGuids[creature->GetEntry()] = creature->GetDbGuid();
                RestoreLinkedBossRespawns();
            }
            m_npcEntryGuidStore[creature->GetEntry()] = creature->GetObjectGuid();
            break;
        case NPC_CLAW_TENTACLE:
        case NPC_EYE_TENTACLE:
        case NPC_GIANT_CLAW_TENTACLE:
        case NPC_GIANT_EYE_TENTACLE:
        case NPC_FLESH_TENTACLE:
        case NPC_TENTACLE_PORTAL:
        case NPC_GIANT_TENTACLE_PORTAL:
        case NPC_EXIT_TRIGGER:
            if (GetData(TYPE_CTHUN) == IN_PROGRESS && creature->IsTemporarySummon())
                m_cthunSummons.insert(creature->GetObjectGuid());
            break;
    }
}

void instance_temple_of_ahnqiraj::OnObjectCreate(GameObject* go)
{
    switch (go->GetEntry())
    {
        case GO_SKERAM_GATE:
            if (m_encounter[TYPE_SKERAM] == DONE)
                go->SetGoState(GO_STATE_ACTIVE);
            break;
        case GO_TWINS_ENTER_DOOR:
            go->SetGoState(m_encounter[TYPE_HUHURAN] == DONE && m_encounter[TYPE_TWINS] != IN_PROGRESS &&
                m_encounter[TYPE_TWINS] != FAIL ? GO_STATE_ACTIVE : GO_STATE_READY);
            break;
        case GO_TWINS_EXIT_DOOR:
            if (m_encounter[TYPE_TWINS] == DONE)
                go->SetGoState(GO_STATE_ACTIVE);
            break;
        case GO_SANDWORM_BASE:
            break;

        default:
            return;
    }

    m_goEntryGuidStore[go->GetEntry()] = go->GetObjectGuid();
}

void instance_temple_of_ahnqiraj::OnCreatureRespawn(Creature* creature)
{
    if (IsSarturaGroupMember(*creature))
        creature->GetCombatManager().SetLeashingCheck([](Unit*, float x, float y, float z)
        {
            return !IsInSarturaRoom(x, y, z);
        });

    switch (creature->GetEntry())
    {
        case NPC_CLAW_TENTACLE:
        case NPC_EYE_TENTACLE:
        case NPC_GIANT_CLAW_TENTACLE:
        case NPC_GIANT_EYE_TENTACLE:
            if (GetData(TYPE_CTHUN) == IN_PROGRESS && creature->IsTemporarySummon())
            {
                creature->CastSpell(nullptr, SPELL_BIRTH_TENTACLE, TRIGGERED_OLD_TRIGGERED);
                creature->SetInCombatWithZone();
                if (Player* target = instance->GetPlayer(creature->GetSpawnerGuid()); target && IsCthunSurfacePlayer(*target))
                    creature->AI()->AttackStart(target);
            }
            break;
        case NPC_QIRAJI_SCARAB:
        case NPC_QIRAJI_SCORPION:
            creature->SetCorpseDelay(5);
            break;
        case NPC_EXIT_TRIGGER:
            creature->SetInCombatWithZone(false);
            if (creature->AI())
                creature->AI()->SetCombatMovement(false);
            break;
    }   
}

bool instance_temple_of_ahnqiraj::IsBugTrioDeathConsumed() const
{
    return GetData(TYPE_BUG_TRIO) == IN_PROGRESS && m_bugTrioDeaths.size() < std::size(bugTrioEntries) - 1;
}

void instance_temple_of_ahnqiraj::RestoreDefeatedBossRespawn(Creature const& creature, uint32 encounter)
{
    if (!creature.HasStaticDBSpawnData() || GetData(encounter) != DONE)
        return;

    uint32 const dbGuid = creature.GetDbGuid();
    CreatureData const* spawn = sObjectMgr.GetCreatureData(dbGuid);
    MapPersistentState* state = instance->GetPersistentState();
    time_t const now = time(nullptr);
    // DONE can be saved before the creature's death timer reaches the database.
    if (spawn && state->GetCreatureRespawnTime(dbGuid) <= now)
        state->SaveCreatureRespawnTime(dbGuid, now + spawn->GetRandomRespawnTime());
}

void instance_temple_of_ahnqiraj::RestoreLinkedBossRespawns()
{
    if (m_linkedBossRespawnsRestored)
        return;

    m_linkedBossRespawnsRestored = true;
    // Linked creatures can check their master's timer before the master is created.
    MapPersistentState* state = instance->GetPersistentState();
    time_t const now = time(nullptr);
    auto restoreRespawn = [this, state, now](CreatureDataPair const& spawn)
    {
        if (spawn.second.mapid != instance->GetId())
            return false;

        uint32 const entry = spawn.second.id;
        uint32 encounter;
        if (entry == NPC_VEKLOR || entry == NPC_VEKNILASH)
            encounter = TYPE_TWINS;
        else if (entry == NPC_KRI || entry == NPC_YAUJ || entry == NPC_VEM)
            encounter = TYPE_BUG_TRIO;
        else if (entry == NPC_OURO_SPAWNER)
            encounter = TYPE_OURO;
        else if (entry == NPC_FANKRISS && GetData(TYPE_FANKRISS) == DONE)
            encounter = TYPE_FANKRISS;
        else if (entry == NPC_EYE_OF_CTHUN || entry == NPC_CTHUN)
        {
            encounter = TYPE_CTHUN;
            m_cthunSpawnGuids[entry] = spawn.first;
        }
        else
            return false;

        bool const completed = GetData(encounter) == DONE;
        time_t const respawn = state->GetCreatureRespawnTime(spawn.first);
        if (completed && respawn <= now)
            // The completion save may have reached the database before the final death timer.
            state->SaveCreatureRespawnTime(spawn.first, now + std::max(1u, spawn.second.GetRandomRespawnTime()));
        else if (!completed && respawn)
            state->SaveCreatureRespawnTime(spawn.first, 0);
        return false;
    };
    sObjectMgr.DoCreatureData(restoreRespawn);
}

void instance_temple_of_ahnqiraj::ResetBugTrio()
{
    m_bugTrioDeaths.clear();
    for (ObjectGuid guid : m_bugTrioSpawns)
        if (Creature* spawn = instance->GetCreature(guid))
            spawn->ForcedDespawn();
    m_bugTrioSpawns.clear();

    for (uint32 entry : bugTrioEntries)
    {
        if (Creature* boss = GetSingleCreatureFromStorage(entry, true))
        {
            if (!boss->IsAlive())
                boss->Respawn();
            else if (boss->AI())
                boss->AI()->EnterEvadeMode();
        }
    }
}

void instance_temple_of_ahnqiraj::UpdateSarturaReset()
{
    if (GetData(TYPE_SARTURA) != FAIL)
        return;

    if (CreatureGroup* group = GetSarturaGroup(*instance))
    {
        for (auto const& member : group->GetGroupEntry().DbGuids)
            if (Creature* creature = instance->GetCreature(member.DbGuid))
                if (creature->IsAlive() && creature->IsInCombat() && !creature->GetCombatManager().IsEvadingHome())
                    creature->AI()->EnterEvadeMode();

        if (!group->IsOutOfCombat() || group->IsEvading())
            return;

        // Remove any corpses still occupying the group's slots before reopening the encounter.
        for (auto const& member : group->GetGroupEntry().DbGuids)
            if (Creature* creature = instance->GetCreature(member.DbGuid))
                if (!creature->IsAlive())
                    creature->RemoveCorpse();

        group->ClearRespawnTimes();
    }

    SetData(TYPE_SARTURA, NOT_STARTED);
}

void instance_temple_of_ahnqiraj::ApplyTwinDamage(Creature& target, uint32& damage)
{
    if (GetData(TYPE_TWINS) == FAIL || GetData(TYPE_TWINS) == DONE)
    {
        damage = 0;
        return;
    }

    Creature* brother = GetSingleCreatureFromStorage(OtherEmperor(target.GetEntry()));
    if (!damage || !brother || !brother->IsAlive())
        return;

    // One point on either emperor is worth the other's maximum health in the shared pool.
    // Keep that precision across hits and only round when displaying each emperor's health.
    uint32 const scale = brother->GetMaxHealth();
    if (!m_twinsHealth)
        m_twinsHealth = uint64(target.GetHealth()) * scale;

    uint64 const loss = uint64(damage) * scale;
    if (loss >= m_twinsHealth)
    {
        m_twinsHealth = 0;
        damage = std::max(damage, target.GetHealth());
        return;
    }

    m_twinsHealth -= loss;
    uint32 const remaining = TwinHealthAtScale(m_twinsHealth, scale);
    damage = target.GetHealth() - std::min(target.GetHealth(), remaining);
    brother->SetHealth(TwinHealthAtScale(m_twinsHealth, target.GetMaxHealth()));
}

void instance_temple_of_ahnqiraj::ApplyTwinHealing(Creature& target)
{
    if (!m_twinsHealth || GetData(TYPE_TWINS) != IN_PROGRESS)
        return;

    Creature* brother = GetSingleCreatureFromStorage(OtherEmperor(target.GetEntry()));
    if (!brother || !brother->IsAlive())
        return;

    uint32 const scale = brother->GetMaxHealth();
    uint32 const before = TwinHealthAtScale(m_twinsHealth, scale);
    if (target.GetHealth() <= before)
        return;

    uint64 const capacity = uint64(target.GetMaxHealth()) * scale;
    m_twinsHealth = target.GetHealth() == target.GetMaxHealth() ? capacity :
        m_twinsHealth + uint64(target.GetHealth() - before) * scale;
    target.SetHealth(TwinHealthAtScale(m_twinsHealth, scale));
    brother->SetHealth(TwinHealthAtScale(m_twinsHealth, target.GetMaxHealth()));
}

void instance_temple_of_ahnqiraj::TrackTwinBug(Creature const& bug)
{
    m_twinsBugs.insert(bug.GetObjectGuid());
}

void instance_temple_of_ahnqiraj::ClearTwinBugs()
{
    for (ObjectGuid guid : m_twinsBugs)
    {
        if (Creature* bug = instance->GetCreature(guid))
        {
            bug->RemoveAurasDueToSpell(SPELL_MUTATE_BUG);
            bug->RemoveAurasDueToSpell(SPELL_EXPLODE_BUG);
        }
    }
    m_twinsBugs.clear();
}

void instance_temple_of_ahnqiraj::UpdateTwinsReset()
{
    if (GetData(TYPE_TWINS) != FAIL)
        return;

    bool returningHome = false;
    for (uint32 entry : twinEntries)
    {
        if (Creature* boss = GetSingleCreatureFromStorage(entry, true))
        {
            if (!boss->IsAlive())
                boss->Respawn();
            else if (boss->IsInCombat() && !boss->GetCombatManager().IsEvadingHome())
                boss->AI()->EnterEvadeMode();
            returningHome |= boss->GetCombatManager().IsEvadingHome();
        }
    }

    if (!returningHome)
        SetData(TYPE_TWINS, NOT_STARTED);
}

bool instance_temple_of_ahnqiraj::IsInsideOuroRoom(WorldObject const& object) const
{
    Creature const* spawner = GetSingleCreatureFromStorage(NPC_OURO_SPAWNER, true);
    if (!spawner)
        return false;

    Position const& center = spawner->GetRespawnPosition();
    return std::abs(object.GetPositionZ() - center.z) <= OURO_ROOM_HEIGHT &&
        object.GetDistance(center.x, center.y, center.z, DIST_CALC_NONE) <= OURO_ROOM_RADIUS * OURO_ROOM_RADIUS;
}

bool instance_temple_of_ahnqiraj::IsOuroParticipant(Player const& player) const
{
    return player.IsAlive() && !player.IsGameMaster() && !player.IsFeigningDeathSuccessfully() &&
        IsInsideOuroRoom(player);
}

void instance_temple_of_ahnqiraj::RemoveOuroBase()
{
    if (GameObject* base = GetSingleGameObjectFromStorage(GO_SANDWORM_BASE, true))
    {
        base->SetLootState(GO_JUST_DEACTIVATED);
        base->SetForcedDespawn();
    }
    m_goEntryGuidStore.erase(GO_SANDWORM_BASE);
}

void instance_temple_of_ahnqiraj::ClearOuroEncounter(bool despawnBoss)
{
    ObjectGuid const boss = m_ouroBoss;
    m_ouroBoss.Clear();
    auto summons = std::move(m_ouroSummons);
    m_ouroSummons.clear();
    for (ObjectGuid guid : summons)
        if (Creature* summon = instance->GetCreature(guid))
            summon->ForcedDespawn();

    RemoveOuroBase();
    if (despawnBoss)
        if (Creature* ouro = instance->GetCreature(boss))
            ouro->ForcedDespawn();
}

void instance_temple_of_ahnqiraj::UpdateOuroEncounter(uint32 diff)
{
    if (GetData(TYPE_OURO) != IN_PROGRESS)
        return;

    if (m_ouroCheckTimer > diff)
    {
        m_ouroCheckTimer -= diff;
        return;
    }
    m_ouroCheckTimer = 1000;

    if (Creature* ouro = instance->GetCreature(m_ouroBoss); ouro && ouro->IsAlive())
        for (auto const& reference : instance->GetPlayers())
            if (Player const* player = reference.getSource(); player && IsOuroParticipant(*player))
                return;

    SetData(TYPE_OURO, FAIL);
}

bool instance_temple_of_ahnqiraj::IsCthunStomachPlayer(Player const& player) const
{
    return IsInsideCthunStomach(player) || m_cthunStomachPlayers.count(player.GetObjectGuid());
}

bool instance_temple_of_ahnqiraj::IsCthunSurfacePlayer(Player const& player) const
{
    return player.GetMap() == instance && player.IsAlive() && !player.IsGameMaster() &&
        !player.IsFeigningDeathSuccessfully() && !IsCthunStomachPlayer(player) &&
        std::abs(player.GetPositionZ() - CTHUN_EXIT_Z) <= CTHUN_ROOM_HEIGHT &&
        player.GetDistance(CTHUN_EXIT_X, CTHUN_EXIT_Y, CTHUN_EXIT_Z, DIST_CALC_NONE) <= CTHUN_ROOM_RADIUS * CTHUN_ROOM_RADIUS;
}

Player* instance_temple_of_ahnqiraj::SelectCthunSurfacePlayer(Creature const& caster, bool requireLineOfSight) const
{
    std::vector<Player*> players;
    for (auto const& reference : instance->GetPlayers())
        if (Player* player = reference.getSource(); player && IsCthunSurfacePlayer(*player) &&
            (!requireLineOfSight || caster.IsWithinLOSInMap(player)))
            players.push_back(player);

    return players.empty() ? nullptr : players[urand(0, players.size() - 1)];
}

void instance_temple_of_ahnqiraj::SwallowCthunPlayer(Player& player)
{
    if (GetData(TYPE_CTHUN) != IN_PROGRESS || m_cthunPhase != CthunPhase::Body || !IsCthunSurfacePlayer(player))
        return;

    if (player.CastSpell(nullptr, SPELL_DIGESTIVE_ACID_TELEPORT, TRIGGERED_OLD_TRIGGERED) == SPELL_CAST_OK)
        m_cthunStomachPlayers.insert(player.GetObjectGuid());
}

void instance_temple_of_ahnqiraj::ReleaseCthunStomachPlayer(Player& player, bool launch)
{
    ObjectGuid const guid = player.GetObjectGuid();
    m_cthunStomachPlayers.erase(guid);
    player.RemoveAurasDueToSpell(SPELL_DIGESTIVE_ACID);

    if (launch)
        m_cthunExitLaunches.insert(guid);
    player.NearTeleportTo(CTHUN_EXIT_X, CTHUN_EXIT_Y, CTHUN_EXIT_Z, frand(0.0f, 2.0f * M_PI_F));
}

void instance_temple_of_ahnqiraj::CancelCthunSwallows()
{
    for (auto const& reference : instance->GetPlayers())
        if (Player* player = reference.getSource())
            player->RemoveAurasDueToSpell(SPELL_SUMMON_MOUTH_TENTACLE);
}

void instance_temple_of_ahnqiraj::ClearCthunEncounter(bool wipe)
{
    CancelCthunSwallows();
    for (auto const& reference : instance->GetPlayers())
        if (Player* player = reference.getSource(); player && IsCthunStomachPlayer(*player))
        {
            ReleaseCthunStomachPlayer(*player, false);
            if (wipe && player->IsAlive())
                player->CastSpell(nullptr, SPELL_PORT_OUT_STOMACH_EFFECT, TRIGGERED_OLD_TRIGGERED);
        }
    m_cthunStomachPlayers.clear();
    m_cthunExitLaunches.clear();

    auto summons = std::move(m_cthunSummons);
    m_cthunSummons.clear();
    for (ObjectGuid guid : summons)
        if (Creature* summon = instance->GetCreature(guid))
            summon->ForcedDespawn();

    if (!wipe)
        return;

    m_cthunPhase = CthunPhase::Eye;
    for (uint32 entry : cthunEntries)
    {
        Creature* creature = GetSingleCreatureFromStorage(entry, true);
        if (creature)
        {
            creature->SetRespawnDelay(60, true);
            creature->ForcedDespawn();
        }
        if (!creature || creature->IsUsingNewSpawningSystem())
            if (auto const spawn = m_cthunSpawnGuids.find(entry); spawn != m_cthunSpawnGuids.end())
                instance->GetSpawnManager().RespawnCreature(spawn->second, 60);
    }
}

void instance_temple_of_ahnqiraj::UpdateCthunEncounter(uint32 diff)
{
    if (GetData(TYPE_CTHUN) != IN_PROGRESS)
        return;

    if (m_cthunCheckTimer > diff)
    {
        m_cthunCheckTimer -= diff;
        return;
    }
    m_cthunCheckTimer = 1000;

    Creature* body = nullptr;
    if (m_cthunPhase == CthunPhase::Body || m_cthunPhase == CthunPhase::Weakened)
        body = GetSingleCreatureFromStorage(NPC_CTHUN, true);

    bool surfacePlayerFound = false;
    for (auto const& reference : instance->GetPlayers())
    {
        Player* player = reference.getSource();
        if (!player)
            continue;

        if (IsCthunSurfacePlayer(*player))
            surfacePlayerFound = true;

        if (!player->IsBeingTeleported() && m_cthunExitLaunches.erase(player->GetObjectGuid()))
            if (player->IsAlive())
                player->KnockBackWithAngle(player->GetOrientation(), 50.0f, 15.0f); // Exit Stomach (26230).

        // Wait for the teleport acknowledgement before applying an aura that is removed on transfer.
        if (body && player->IsAlive() && !player->IsGameMaster() && !player->IsBeingTeleported() &&
            IsInsideCthunStomach(*player))
        {
            m_cthunStomachPlayers.insert(player->GetObjectGuid());
            if (!player->HasAura(SPELL_DIGESTIVE_ACID))
                body->CastSpell(player, SPELL_DIGESTIVE_ACID, TRIGGERED_OLD_TRIGGERED | TRIGGERED_IGNORE_HIT_CALCULATION);
        }
    }

    if (!surfacePlayerFound)
        SetData(TYPE_CTHUN, FAIL);
}

void instance_temple_of_ahnqiraj::SetData(uint32 type, uint32 data)
{
    switch (type)
    {
        case TYPE_SKERAM:
            m_encounter[type] = data;
            if (data == DONE)
                DoUseDoorOrButton(GO_SKERAM_GATE);
            break;
        case TYPE_BUG_TRIO:
            if (m_encounter[type] == DONE || m_encounter[type] == data)
                return;
            m_encounter[type] = data;
            if (data == FAIL)
                ResetBugTrio();
            else if (data == DONE)
                m_bugTrioSpawns.clear();
            break;
        case TYPE_SARTURA:
            if (m_encounter[type] == DONE || m_encounter[type] == data)
                return;
            m_encounter[type] = data;
            break;
        case TYPE_FANKRISS:
            if (m_encounter[type] == DONE || m_encounter[type] == data)
                return;
            m_encounter[type] = data;
            break;
        case TYPE_VISCIDUS:
            if (m_encounter[type] == DONE || m_encounter[type] == data)
                return;
            m_encounter[type] = data;
            break;
        case TYPE_HUHURAN:
            if (m_encounter[type] == DONE || m_encounter[type] == data)
                return;
            m_encounter[type] = data;
            if (data == DONE && m_encounter[TYPE_TWINS] != IN_PROGRESS && m_encounter[TYPE_TWINS] != FAIL)
                DoUseOpenableObject(GO_TWINS_ENTER_DOOR, true);
            break;
        case TYPE_TWINS:
            if (m_encounter[type] == DONE || m_encounter[type] == data ||
                (m_encounter[type] == FAIL && data == IN_PROGRESS))
                return;

            m_encounter[type] = data;
            DoUseOpenableObject(GO_TWINS_ENTER_DOOR, m_encounter[TYPE_HUHURAN] == DONE && data != IN_PROGRESS && data != FAIL);
            if (data == FAIL || data == DONE)
            {
                m_twinsHealth = 0;
                ClearTwinBugs();
            }
            if (data == DONE)
                DoUseOpenableObject(GO_TWINS_EXIT_DOOR, true);
            break;
        case TYPE_OURO:
            if (m_encounter[type] == DONE || m_encounter[type] == data)
                return;

            m_encounter[type] = data;
            m_ouroCheckTimer = 1000;
            if (data == DONE || data == FAIL)
                ClearOuroEncounter(data == FAIL);
            if (data == FAIL)
            {
                if (Creature* spawner = GetSingleCreatureFromStorage(NPC_OURO_SPAWNER, true))
                {
                    if (!spawner->IsAlive())
                        spawner->Respawn();
                    else if (spawner->IsInCombat())
                        spawner->AI()->EnterEvadeMode();
                }
                m_encounter[type] = NOT_STARTED;
            }
            break;
        case TYPE_CTHUN:
            if (m_encounter[type] == DONE || m_encounter[type] == data ||
                ((data == FAIL || data == DONE) && m_encounter[type] != IN_PROGRESS))
                return;
            m_encounter[type] = data;
            if (data == FAIL || data == DONE)
                ClearCthunEncounter(data == FAIL);
            else if (data == IN_PROGRESS)
                m_cthunCheckTimer = 1000;
            break;
        case TYPE_TWINS_INTRO:
            m_encounter[type] = data;
            break;
    }

    if (data == DONE)
    {
        OUT_SAVE_INST_DATA;

        std::ostringstream saveStream;
        saveStream << m_encounter[0] << " " << m_encounter[1] << " " << m_encounter[2] << " " << m_encounter[3] << " "
                   << m_encounter[4] << " " << m_encounter[5] << " " << m_encounter[6] << " " << m_encounter[7] << " "
                   << m_encounter[8] << " " << m_encounter[9];

        m_strInstData = saveStream.str();

        SaveToDB();
        OUT_SAVE_INST_DATA_COMPLETE;
    }
}

void instance_temple_of_ahnqiraj::Load(const char* chrIn)
{
    if (!chrIn)
    {
        OUT_LOAD_INST_DATA_FAIL;
        return;
    }

    OUT_LOAD_INST_DATA(chrIn);

    std::istringstream loadStream(chrIn);
    loadStream >> m_encounter[0] >> m_encounter[1] >> m_encounter[2] >> m_encounter[3]
               >> m_encounter[4] >> m_encounter[5] >> m_encounter[6] >> m_encounter[7]
               >> m_encounter[8] >> m_encounter[9];

    for (uint32& i : m_encounter)
    {
        if (i == IN_PROGRESS)
            i = NOT_STARTED;
    }

    if (GetData(TYPE_SARTURA) == FAIL)
        m_encounter[TYPE_SARTURA] = NOT_STARTED;
    if (GetData(TYPE_TWINS) == FAIL)
        m_encounter[TYPE_TWINS] = NOT_STARTED;
    if (GetData(TYPE_OURO) == FAIL)
        m_encounter[TYPE_OURO] = NOT_STARTED;
    if (GetData(TYPE_CTHUN) == FAIL)
        m_encounter[TYPE_CTHUN] = NOT_STARTED;

    OUT_LOAD_INST_DATA_COMPLETE;
}

uint32 instance_temple_of_ahnqiraj::GetData(uint32 type) const
{
    if (type < MAX_ENCOUNTER)
        return m_encounter[type];

    return 0;
}

void instance_temple_of_ahnqiraj::UpdateSentinelResets()
{
    for (auto itr = m_sentinelResets.begin(); itr != m_sentinelResets.end();)
    {
        SpawnGroup* spawn = instance->GetSpawnManager().GetSpawnGroup(*itr);
        CreatureGroup* group = spawn ? spawn->GetCreatureGroup() : nullptr;
        if (group && (!group->IsOutOfCombat() || group->IsEvading()))
        {
            ++itr;
            continue;
        }

        if (group && CanSpawnCreatureGroup(*itr))
        {
            for (SpawnGroupDbGuids const& member : group->GetGroupEntry().DbGuids)
                if (Creature* creature = instance->GetCreature(member.DbGuid); creature && creature->IsDead())
                    creature->RemoveCorpse();
            group->ClearRespawnTimes();
        }
        itr = m_sentinelResets.erase(itr);
    }
}

void instance_temple_of_ahnqiraj::WhisperCthun()
{
    Creature* cthun = GetSingleCreatureFromStorage(NPC_CTHUN, true);
    if (!cthun)
        return;

    TimePoint const now = instance->GetCurrentClockTime();
    for (auto itr = m_cthunWhisperCooldowns.begin(); itr != m_cthunWhisperCooldowns.end();)
    {
        if (itr->second <= now)
            itr = m_cthunWhisperCooldowns.erase(itr);
        else
            ++itr;
    }

    std::vector<Player*> players;
    for (auto const& reference : instance->GetPlayers())
        if (Player* player = reference.getSource(); player && player->IsAlive() && !player->IsGameMaster() &&
            !player->IsInCombat() && !m_cthunWhisperCooldowns.count(player->GetObjectGuid()))
            players.push_back(player);

    if (!players.empty())
    {
        Player* player = players[urand(0, players.size() - 1)];
        DoScriptText(SAY_CTHUN_WHISPER_1 - int32(urand(0, 7)), cthun, player);
        m_cthunWhisperCooldowns[player->GetObjectGuid()] = now + std::chrono::minutes(10);
    }
}

void instance_temple_of_ahnqiraj::Update(uint32 diff)
{
    DialogueUpdate(diff);
    UpdateSentinelResets();
    UpdateSarturaReset();
    UpdateTwinsReset();
    UpdateOuroEncounter(diff);
    UpdateCthunEncounter(diff);

    if (GetData(TYPE_SKERAM) == NOT_STARTED)
    {
        if (m_uiSkeramProphecyTimer < diff)
        {
            if (Player* player = GetPlayerInMap())
                player->GetMap()->PlayDirectSoundToMap(sound_skeram_prophecy[urand(0, 4)]);
            m_uiSkeramProphecyTimer = urand(3, 4) * MINUTE * IN_MILLISECONDS;   // Timer is guesswork
        }
        else
            m_uiSkeramProphecyTimer -= diff;
    }

    if (GetData(TYPE_CTHUN) == IN_PROGRESS || GetData(TYPE_CTHUN) == DONE)
        return;

    if (m_uiCthunWhisperTimer <= diff)
    {
        WhisperCthun();
        m_uiCthunWhisperTimer = urand(90 * IN_MILLISECONDS, 5 * MINUTE * IN_MILLISECONDS);
    }
    else
        m_uiCthunWhisperTimer -= diff;
}

struct ObsidianNullify : public SpellScript
{
    void OnHit(Spell* spell, SpellMissInfo miss) const override
    {
        Unit* target = spell->GetUnitTarget();
        uint32 const nullify = spell->m_spellInfo->Id;
        if (miss != SPELL_MISS_NONE || !target || !target->IsPlayer() || !target->IsAlive() || !target->HasAura(nullify))
            return;

        std::vector<std::pair<uint32, ObjectGuid>> buffs;
        for (auto const& [id, holder] : target->GetSpellAuraHolderMap())
            if (id != nullify && holder->IsPositive() && !holder->IsPassive())
                buffs.emplace_back(id, holder->GetCasterGuid());

        for (auto const& [id, caster] : buffs)
            if (SpellAuraHolder* holder = target->GetSpellAuraHolder(id, caster); holder && holder->IsPositive() && !holder->IsPassive())
                target->RemoveSpellAuraHolder(holder, AURA_REMOVE_BY_DISPEL);

        target->SetHealth(1);
    }
};

struct VeknissCatalyst : public SpellScript
{
    bool OnCheckTarget(Spell const* /*spell*/, Unit* target, SpellEffectIndex /*effect*/) const override
    {
        return target->IsCreature() && target->GetEntry() == NPC_VEKNISS_DRONE && target->IsAlive();
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effect) const override
    {
        Unit* soldier = spell->GetCaster();
        Unit* drone = spell->GetUnitTarget();
        if (effect != EFFECT_INDEX_0 || !soldier || soldier->GetEntry() != NPC_VEKNISS_SOLDIER || !drone || drone->IsInCombat())
            return;

        if (Unit* enemy = soldier->GetVictim(); enemy && enemy->IsAlive() && drone->AI())
            drone->AI()->AttackStart(enemy);
    }
};

bool AreaTrigger_at_temple_ahnqiraj(Player* player, AreaTriggerEntry const* at)
{
    if (at->id == AREATRIGGER_TWIN_EMPERORS || at->id == AREATRIGGER_SARTURA)
    {
        if (player->IsGameMaster() || !player->IsAlive())
            return false;

        if (instance_temple_of_ahnqiraj* instance = dynamic_cast<instance_temple_of_ahnqiraj*>(player->GetInstanceData()))
            instance->DoHandleTempleAreaTrigger(at->id, player);
    }

    return false;
}

bool ProcessEventId_event_reset_cthun(uint32 /*eventId*/, Object* source, Object* /*target*/, bool /*isStart*/)
{
    if (source->IsCreature())
    {
        if (instance_temple_of_ahnqiraj* instance = dynamic_cast<instance_temple_of_ahnqiraj*>(static_cast<Creature*>(source)->GetInstanceData()))
        {
            instance->SetData(TYPE_CTHUN, FAIL);
            return true;
        }
    }
    return false;
}

void AddSC_instance_temple_of_ahnqiraj()
{
    Script* pNewScript = new Script;
    pNewScript->Name = "instance_temple_of_ahnqiraj";
    pNewScript->GetInstanceData = &GetNewInstanceScript<instance_temple_of_ahnqiraj>;
    pNewScript->RegisterSelf();

    pNewScript = new Script;
    pNewScript->Name = "at_temple_ahnqiraj";
    pNewScript->pAreaTrigger = &AreaTrigger_at_temple_ahnqiraj;
    pNewScript->RegisterSelf();

    pNewScript = new Script;
    pNewScript->Name = "event_cthun_reset";
    pNewScript->pProcessEventId = &ProcessEventId_event_reset_cthun;
    pNewScript->RegisterSelf();

    RegisterSpellScript<ObsidianNullify>("spell_obsidian_nullify");
    RegisterSpellScript<VeknissCatalyst>("spell_vekniss_catalyst");
}
