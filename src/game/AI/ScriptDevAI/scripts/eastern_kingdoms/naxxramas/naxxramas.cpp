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
SDName: Instance_Naxxramas
SD%Complete: 100
SDComment:
SDCategory: Naxxramas
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "Entities/TemporarySpawn.h"
#include "Maps/SpawnGroup.h"
#include "naxxramas.h"

static constexpr uint32 heiganPassageGroups[] = {5330001, 5330025, 5330026, 5330027};

static constexpr uint32 horsemenEntries[] = {NPC_MOGRAINE, NPC_ZELIEK, NPC_THANE, NPC_BLAUMEUX};

enum HorsemanSpiritSpells
{
    SPELL_SUMMON_MOGRAINE_SPIRIT = 28928,
    SPELL_SUMMON_BLAUMEUX_SPIRIT = 28931,
    SPELL_SUMMON_KORTHAZZ_SPIRIT = 28932,
    SPELL_SUMMON_ZELIEK_SPIRIT   = 28934,
};

static const DialogueEntry naxxDialogue[] =
{
    {NPC_KELTHUZAD,         0,                10000},
    {SAY_SAPP_DIALOG1,      NPC_KELTHUZAD,    5000},
    {SAY_SAPP_DIALOG2_LICH, NPC_THE_LICHKING, 17000},
    {SAY_SAPP_DIALOG3,      NPC_KELTHUZAD,    6000},
    {SAY_SAPP_DIALOG4_LICH, NPC_THE_LICHKING, 8000},
    {SAY_SAPP_DIALOG5,      NPC_KELTHUZAD,    0},
    {NPC_THANE,             0,                10000},
    {SAY_KORT_TAUNT1,       NPC_THANE,        5000},
    {SAY_ZELI_TAUNT1,       NPC_ZELIEK,       6000},
    {SAY_BLAU_TAUNT1,       NPC_BLAUMEUX,     6000},
    {SAY_MORG_TAUNT1,       NPC_MOGRAINE,     7000},
    {SAY_BLAU_TAUNT2,       NPC_BLAUMEUX,     6000},
    {SAY_ZELI_TAUNT2,       NPC_ZELIEK,       5000},
    {SAY_KORT_TAUNT2,       NPC_THANE,        7000},
    {SAY_MORG_TAUNT2,       NPC_MOGRAINE,     0},
    {SAY_FAERLINA_INTRO,    NPC_FAERLINA,     10000},
    {FOLLOWERS_STAND,       0,                3000},
    {FOLLOWERS_AURA,        0,                30000},
    {FOLLOWERS_KNEEL,       0,                0},
    {0,                     0,                0}
};

instance_naxxramas::instance_naxxramas(Map* map) : ScriptedInstance(map), DialogueHelper(naxxDialogue),
    m_sapphironSpawnTimer(0),
    m_tauntTimer(0),
    m_horsemenTauntTimer(30 * MINUTE * IN_MILLISECONDS),
    m_livingPoisonTimer(0),
    m_despawnKTTriggerTimer(0),
    m_screamsTimer(2 * MINUTE * IN_MILLISECONDS),
    isFaerlinaIntroDone(false)
{
    Initialize();
}

void instance_naxxramas::Initialize()
{
    memset(&m_auiEncounter, 0, sizeof(m_auiEncounter));

    InitializeDialogueHelper(this);
}

void instance_naxxramas::JustDidDialogueStep(int32 entry)
{
    switch (entry)
    {
        case FOLLOWERS_STAND:
        {
            isFaerlinaIntroDone = true;
            for (auto& followerGuid : m_faerlinaFollowersList)
            {
                if (Creature* follower = instance->GetCreature(followerGuid))
                {
                    if (follower->IsAlive() && !follower->IsInCombat())
                        follower->SetStandState(UNIT_STAND_STATE_STAND);
                }
            }
            break;
        }
        case FOLLOWERS_AURA:
        {
            for (auto& followerGuid : m_faerlinaFollowersList)
            {
                if (Creature* follower = instance->GetCreature(followerGuid))
                {
                    if (follower->IsAlive() && !follower->IsInCombat())
                        follower->CastSpell(follower, SPELL_DARK_CHANNELING, TRIGGERED_OLD_TRIGGERED);
                }
            }
            break;
        }
        case FOLLOWERS_KNEEL:
        {
            for (auto& followerGuid : m_faerlinaFollowersList)
            {
                if (Creature* follower = instance->GetCreature(followerGuid))
                {
                    if (follower->IsAlive() && !follower->IsInCombat())
                    {
                        follower->RemoveAurasDueToSpell(SPELL_DARK_CHANNELING);
                        follower->SetStandState(UNIT_STAND_STATE_KNEEL);
                    }
                }
            }
            break;
        }
        default:
            break;
    }
}

static void ClearThaddiusCharges(Player& player)
{
    player.RemoveAurasDueToSpell(SPELL_THADDIUS_POSITIVE_CHARGE);
    player.RemoveAurasDueToSpell(SPELL_THADDIUS_NEGATIVE_CHARGE);
    player.RemoveAurasDueToSpell(SPELL_THADDIUS_POSITIVE_CHARGE_BUFF);
    player.RemoveAurasDueToSpell(SPELL_THADDIUS_NEGATIVE_CHARGE_BUFF);
}

static void ClearSapphironAuras(Player& player)
{
    player.RemoveAurasDueToSpell(SPELL_SAPPHIRON_ICEBOLT);
    player.RemoveAurasDueToSpell(SPELL_SAPPHIRON_ICEBOLT_IMMUNITY);
    player.RemoveAurasDueToSpell(SPELL_SAPPHIRON_FROST_AURA_DAMAGE);
    player.RemoveAurasDueToSpell(SPELL_SAPPHIRON_LIFE_DRAIN);
    player.RemoveAurasDueToSpell(SPELL_SAPPHIRON_BLIZZARD_CHILL);
}

static void ClearKelThuzadAuras(Player& player)
{
    player.RemoveAurasDueToSpell(SPELL_KELTHUZAD_CHAINS);
    player.RemoveAurasDueToSpell(SPELL_KELTHUZAD_CHAINS_SCALE);
    player.RemoveAurasDueToSpell(SPELL_KELTHUZAD_FROST_BLAST);
    player.RemoveAurasDueToSpell(SPELL_KELTHUZAD_DETONATE_MANA);
}

void instance_naxxramas::OnPlayerEnter(Player* player)
{
    if (m_restoreKelThuzadObjectsOnEnter)
    {
        m_restoreKelThuzadObjectsOnEnter = false;
        UpdateKelThuzadObjects();
    }

    // A persisted injection can outlive the attempt during a disconnect or restart.
    player->RemoveAurasDueToSpell(SPELL_MUTATING_INJECTION);

    if (GetData(TYPE_THADDIUS) != DONE && GetData(TYPE_THADDIUS) != IN_PROGRESS)
        ClearThaddiusCharges(*player);
    else
    {
        if (!player->HasAura(SPELL_THADDIUS_POSITIVE_CHARGE))
            player->RemoveAurasDueToSpell(SPELL_THADDIUS_POSITIVE_CHARGE_BUFF);
        if (!player->HasAura(SPELL_THADDIUS_NEGATIVE_CHARGE))
            player->RemoveAurasDueToSpell(SPELL_THADDIUS_NEGATIVE_CHARGE_BUFF);
    }

    if (GetData(TYPE_SAPPHIRON) != IN_PROGRESS)
        ClearSapphironAuras(*player);
    if (GetData(TYPE_KELTHUZAD) != IN_PROGRESS)
        ClearKelThuzadAuras(*player);

    // A pending birth animation owns the spawn until its timer expires.
    if (GetData(TYPE_SAPPHIRON) == SPECIAL && !m_sapphironSpawnTimer)
        UpdateSapphironSpawn(player);
}

void instance_naxxramas::OnPlayerLeave(Player* player)
{
    player->RemoveAurasDueToSpell(SPELL_MUTATING_INJECTION);
    ClearSapphironAuras(*player);
    ClearKelThuzadAuras(*player);

    if (Creature* maexxna = GetSingleCreatureFromStorage(NPC_MAEXXNA, true); maexxna && maexxna->AI())
        maexxna->AI()->ReceiveAIEvent(AI_EVENT_CUSTOM_A, player, player, 0);
}

void instance_naxxramas::OnCreatureCreate(Creature* creature)
{
    switch (creature->GetEntry())
    {
        case NPC_ANUB_REKHAN:
        case NPC_FAERLINA:
        case NPC_MAEXXNA:
        case NPC_HEIGAN:
        case NPC_GLUTH:
        case NPC_THADDIUS:
        case NPC_STALAGG:
        case NPC_FEUGEN:
        case NPC_ZELIEK:
        case NPC_THANE:
        case NPC_BLAUMEUX:
        case NPC_MOGRAINE:
        case NPC_GOTHIK:
        case NPC_SAPPHIRON:
        case NPC_KELTHUZAD:
        case NPC_THE_LICHKING:
            m_npcEntryGuidStore[creature->GetEntry()] = creature->GetObjectGuid();
            break;
        case NPC_SPIRIT_OF_BLAUMEUX:
        case NPC_SPIRIT_OF_MOGRAINE:
        case NPC_SPIRIT_OF_KORTHAZZ:
        case NPC_SPIRIT_OF_ZELIREK:
        case NPC_HORSEMEN_VOID_ZONE:
            if (creature->IsTemporarySummon())
                m_horsemenSummons.insert(creature->GetObjectGuid());
            break;
        case NPC_HEIGAN_PLAGUE_WAVE:
            if (!creature->IsTemporarySummon())
            {
                m_npcEntryGuidStore[NPC_HEIGAN_PLAGUE_WAVE] = creature->GetObjectGuid();
                creature->SetActiveObjectState(true);
            }
            break;
        case NPC_NAXXRAMAS_TRIGGER:
        {
            m_npcEntryGuidStore[creature->GetEntry()] = creature->GetObjectGuid();
            m_livingPoisonTimer = 5 * IN_MILLISECONDS;
            break;
        }
        case NPC_TOXIC_TUNNEL:
            creature->SetCanEnterCombat(false);
            break;
        case NPC_NAXXRAMAS_CULTIST:
        case NPC_NAXXRAMAS_ACOLYTE:
        {
            m_faerlinaFollowersList.push_back(creature->GetObjectGuid());
            break;
        }
        case NPC_NAXXRAMAS_WORSHIPPER:
            m_faerlinaWorshippers.insert(creature->GetObjectGuid());
            break;
        case NPC_DEATHKNIGHT_UNDERSTUDY:
            if (creature->GetDbGuid())
                m_razuviousUnderstudies.insert(creature->GetObjectGuid());
            break;
        case NPC_SUB_BOSS_TRIGGER:  m_gothikTriggerList.insert(creature->GetObjectGuid()); break;
        case NPC_TESLA_COIL:        m_thaddiusTeslaCoils.insert(creature->GetObjectGuid()); break;
        case NPC_UNREL_TRAINEE:
        case NPC_UNREL_DEATH_KNIGHT:
        case NPC_UNREL_RIDER:
        case NPC_SPECT_TRAINEE:
        case NPC_SPECT_DEATH_KNIGHT:
        case NPC_SPECT_RIDER:
        case NPC_SPECT_HORSE:
            if (creature->IsTemporarySummon())
                m_gothikAdds.insert(creature->GetObjectGuid());
            break;
    }
}

static void SetAnubEntranceState(GameObject* door, uint32 encounter)
{
    door->SetGoState(encounter == FAIL || encounter == DONE ? GO_STATE_ACTIVE : GO_STATE_READY);
    if (encounter == IN_PROGRESS)
        door->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
    else
        door->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
}

static void SetFaerlinaDoorState(GameObject* door, uint32 encounter)
{
    bool const open = door->GetEntry() == GO_ARAC_FAER_WEB ? encounter != IN_PROGRESS : encounter == DONE;
    door->SetGoState(open ? GO_STATE_ACTIVE : GO_STATE_READY);
    door->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
}

static void SetMaexxnaEntranceState(GameObject* door, uint32 faerlina, uint32 maexxna)
{
    door->SetGoState(faerlina == DONE && maexxna != IN_PROGRESS ? GO_STATE_ACTIVE : GO_STATE_READY);
    door->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
}

static void SetEncounterDoorState(GameObject* door, bool open)
{
    door->SetGoState(open ? GO_STATE_ACTIVE : GO_STATE_READY);
    door->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
}

static void SetGothikEntranceState(GameObject* door, uint32 razuvious, uint32 gothik)
{
    SetEncounterDoorState(door, razuvious == DONE && gothik != IN_PROGRESS && gothik != SPECIAL);
}

static void SetHorsemenDoorState(GameObject* door, uint32 gothik, uint32 horsemen)
{
    SetEncounterDoorState(door, gothik == DONE && horsemen != IN_PROGRESS);
}

void instance_naxxramas::UpdateHorsemenDoor()
{
    if (GameObject* door = GetSingleGameObjectFromStorage(GO_MILI_HORSEMEN_DOOR, true))
        SetHorsemenDoorState(door, GetData(TYPE_GOTHIK), GetData(TYPE_FOUR_HORSEMEN));
}

static void SetThaddiusEntranceState(GameObject* door, uint32 gluth, uint32 thaddius)
{
    SetEncounterDoorState(door, gluth == DONE && thaddius != IN_PROGRESS);
}

void instance_naxxramas::UpdateGluthDoors()
{
    if (GameObject* exit = GetSingleGameObjectFromStorage(GO_CONS_GLUT_EXIT_DOOR, true))
        SetEncounterDoorState(exit, GetData(TYPE_GLUTH) == DONE);
    if (GameObject* entrance = GetSingleGameObjectFromStorage(GO_CONS_THAD_DOOR, true))
        SetThaddiusEntranceState(entrance, GetData(TYPE_GLUTH), GetData(TYPE_THADDIUS));
}

void instance_naxxramas::UpdateSapphironDoor()
{
    if (GameObject* door = GetSingleGameObjectFromStorage(GO_KELTHUZAD_WATERFALL_DOOR, true))
        SetEncounterDoorState(door, GetData(TYPE_SAPPHIRON) == DONE);
}

void instance_naxxramas::SetKelThuzadWindowsOpen(bool open)
{
    m_kelThuzadWindowsOpen = open;
    for (uint32 entry : {GO_KELTHUZAD_WINDOW_1, GO_KELTHUZAD_WINDOW_2, GO_KELTHUZAD_WINDOW_3, GO_KELTHUZAD_WINDOW_4})
        if (GameObject* window = GetSingleGameObjectFromStorage(entry, true))
            SetEncounterDoorState(window, open);
}

void instance_naxxramas::UpdateKelThuzadObjects()
{
    uint32 const state = GetData(TYPE_KELTHUZAD);
    if (GameObject* door = GetSingleGameObjectFromStorage(GO_KELTHUZAD_EXIT_DOOR, true))
        SetEncounterDoorState(door, state != IN_PROGRESS);
    SetKelThuzadWindowsOpen(state == DONE || (state == IN_PROGRESS && m_kelThuzadWindowsOpen));

    if (GameObject* trigger = GetSingleGameObjectFromStorage(GO_KELTHUZAD_TRIGGER, true))
    {
        if ((state == IN_PROGRESS && !m_despawnKTTriggerTimer) || state == DONE)
        {
            trigger->SetLootState(GO_JUST_DEACTIVATED);
            trigger->SetForcedDespawn();
        }
        else if (state == IN_PROGRESS)
            trigger->SetGoState(GO_STATE_ACTIVE);
        else
        {
            trigger->SetGoState(GO_STATE_READY);
            if (!trigger->IsSpawned())
                trigger->Respawn();
            else
                trigger->SetLootState(GO_READY);
        }
    }
    else if (state == NOT_STARTED || state == FAIL)
    {
        // The spawn manager may have removed the rune from the map during the previous pull.
        auto restoreTrigger = [this](GameObjectDataPair const& spawn)
        {
            if (spawn.second.mapid != instance->GetId() || spawn.second.id != GO_KELTHUZAD_TRIGGER)
                return false;

            uint32 const guid = spawn.first;
            if (instance->GetPersistentState()->GetGORespawnTime(guid))
            {
                instance->GetPersistentState()->SaveGORespawnTime(guid, 0);
                // Naxxramas forces dynamic GUIDs even for the fixed rune. Reopen its queued
                // spawn after a wipe, but leave an unvisited grid to load the rune normally.
                bool const wasCreated = m_goEntryGuidStore.count(GO_KELTHUZAD_TRIGGER) != 0;
                if ((wasCreated && instance->IsDynguidForced()) || sObjectMgr.IsGameObjectDbGuidDynGuided(guid))
                    instance->GetSpawnManager().RespawnGameObject(guid);
            }
            return true;
        };
        sObjectMgr.DoGOData(restoreTrigger);
    }
}

void instance_naxxramas::UpdateSapphironSpawn(Player* player)
{
    m_sapphironSpawnTimer = 0;
    if (GetData(TYPE_SAPPHIRON) != SPECIAL || GetSingleCreatureFromStorage(NPC_SAPPHIRON, true))
        return;

    if (!player || !player->SummonCreature(NPC_SAPPHIRON, sapphironPositions[0], sapphironPositions[1],
        sapphironPositions[2], sapphironPositions[3], TEMPSPAWN_DEAD_DESPAWN, 0))
        m_sapphironSpawnTimer = IN_MILLISECONDS;
}

Creature* instance_naxxramas::GetThaddiusCoil(uint32 addEntry) const
{
    Creature* add = GetSingleCreatureFromStorage(addEntry, true);
    if (!add)
        return nullptr;

    // The coils stand near their own add's spawn point even when the add is dragged away.
    constexpr float maxDistanceSquared = 60.0f * 60.0f;
    float nearestDistance = maxDistanceSquared;
    Creature* nearestCoil = nullptr;
    for (ObjectGuid guid : m_thaddiusTeslaCoils)
    {
        if (Creature* coil = instance->GetCreature(guid); coil && coil->IsAlive())
        {
            float const distance = add->GetRespawnPosition().GetDistance2d(coil->GetRespawnPosition());
            if (distance < nearestDistance)
            {
                nearestDistance = distance;
                nearestCoil = coil;
            }
        }
    }
    return nearestCoil;
}

void instance_naxxramas::SetThaddiusCoilsOverloaded(bool overloaded)
{
    m_thaddiusCoilsOverloaded = overloaded;
    for (uint32 entry : {GO_CONS_NOX_TESLA_FEUGEN, GO_CONS_NOX_TESLA_STALAGG})
        if (GameObject* coil = GetSingleGameObjectFromStorage(entry, true))
            coil->SetGoState(overloaded ? GO_STATE_READY : GO_STATE_ACTIVE);
}

void instance_naxxramas::OnObjectCreate(GameObject* gameObject)
{
    switch (gameObject->GetEntry())
    {
        // Arachnid Quarter
        case GO_ARAC_ANUB_DOOR:
            if (m_auiEncounter[TYPE_ANUB_REKHAN] != NOT_STARTED)
                SetAnubEntranceState(gameObject, m_auiEncounter[TYPE_ANUB_REKHAN]);
            break;
        case GO_ARAC_ANUB_GATE:
            if (m_auiEncounter[TYPE_ANUB_REKHAN] == DONE)
                gameObject->SetGoState(GO_STATE_ACTIVE);
            break;
        case GO_ARAC_FAER_WEB:
        case GO_ARAC_FAER_DOOR:
        case GO_ARAC_MAEX_OUTER_DOOR:
            SetFaerlinaDoorState(gameObject, m_auiEncounter[TYPE_FAERLINA]);
            break;
        case GO_ARAC_MAEX_INNER_DOOR:
            SetMaexxnaEntranceState(gameObject, m_auiEncounter[TYPE_FAERLINA], m_auiEncounter[TYPE_MAEXXNA]);
            break;

        // Plague Quarter
        case GO_PLAG_NOTH_ENTRY_DOOR:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_NOTH] != IN_PROGRESS);
            break;
        case GO_PLAG_NOTH_EXIT_DOOR:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_NOTH] == DONE);
            break;
        case GO_PLAG_HEIG_ENTRY_DOOR:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_NOTH] == DONE && m_auiEncounter[TYPE_HEIGAN] != IN_PROGRESS);
            break;
        case GO_PLAG_HEIG_EXIT_HALLWAY:
            gameObject->SetGoState(m_auiEncounter[TYPE_HEIGAN] == DONE ? GO_STATE_ACTIVE : GO_STATE_READY);
            break;
        case GO_PLAG_LOAT_DOOR:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_HEIGAN] == DONE && m_auiEncounter[TYPE_LOATHEB] != IN_PROGRESS);
            break;

        // Military Quarter
        case GO_MILI_GOTH_ENTRY_GATE:
            SetGothikEntranceState(gameObject, m_auiEncounter[TYPE_RAZUVIOUS], m_auiEncounter[TYPE_GOTHIK]);
            break;
        case GO_MILI_GOTH_EXIT_GATE:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_GOTHIK] == DONE);
            break;
        case GO_MILI_GOTH_COMBAT_GATE:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_GOTHIK] != IN_PROGRESS);
            break;
        case GO_MILI_HORSEMEN_DOOR:
            SetHorsemenDoorState(gameObject, GetData(TYPE_GOTHIK), GetData(TYPE_FOUR_HORSEMEN));
            break;
        case GO_CHEST_HORSEMEN_NORM:
            break;

        // Construct Quarter
        case GO_CONS_PATH_EXIT_DOOR:
            SetEncounterDoorState(gameObject, m_auiEncounter[TYPE_PATCHWERK] == DONE);
            break;
        case GO_CONS_GLUT_EXIT_DOOR:
            SetEncounterDoorState(gameObject, GetData(TYPE_GLUTH) == DONE);
            break;
        case GO_CONS_THAD_DOOR:
            SetThaddiusEntranceState(gameObject, GetData(TYPE_GLUTH), GetData(TYPE_THADDIUS));
            break;
        case GO_CONS_NOX_TESLA_FEUGEN:
        case GO_CONS_NOX_TESLA_STALAGG:
            gameObject->SetGoState(m_thaddiusCoilsOverloaded || GetData(TYPE_THADDIUS) == DONE ? GO_STATE_READY : GO_STATE_ACTIVE);
            break;

        // Frostwyrm Lair
        case GO_KELTHUZAD_WATERFALL_DOOR:
            SetEncounterDoorState(gameObject, GetData(TYPE_SAPPHIRON) == DONE);
            break;
        case GO_KELTHUZAD_EXIT_DOOR:
            SetEncounterDoorState(gameObject, GetData(TYPE_KELTHUZAD) != IN_PROGRESS);
            break;
        case GO_KELTHUZAD_WINDOW_1:
        case GO_KELTHUZAD_WINDOW_2:
        case GO_KELTHUZAD_WINDOW_3:
        case GO_KELTHUZAD_WINDOW_4:
            SetEncounterDoorState(gameObject, m_kelThuzadWindowsOpen || GetData(TYPE_KELTHUZAD) == DONE);
            break;
        case GO_KELTHUZAD_TRIGGER:
            if ((GetData(TYPE_KELTHUZAD) == IN_PROGRESS && !m_despawnKTTriggerTimer) || GetData(TYPE_KELTHUZAD) == DONE)
            {
                gameObject->SetLootState(GO_JUST_DEACTIVATED);
                gameObject->SetForcedDespawn();
            }
            else if (GetData(TYPE_KELTHUZAD) == IN_PROGRESS)
                gameObject->SetGoState(GO_STATE_ACTIVE);
            break;

        // Eyes
        case GO_ARAC_EYE_RAMP:
        case GO_ARAC_EYE_BOSS:
            if (m_auiEncounter[TYPE_MAEXXNA] == DONE)
                gameObject->SetGoState(GO_STATE_ACTIVE);
            break;
        case GO_PLAG_EYE_RAMP:
        case GO_PLAG_EYE_BOSS:
            if (m_auiEncounter[TYPE_LOATHEB] == DONE)
                gameObject->SetGoState(GO_STATE_ACTIVE);
            break;
        case GO_MILI_EYE_RAMP:
        case GO_MILI_EYE_BOSS:
            if (m_auiEncounter[TYPE_FOUR_HORSEMEN] == DONE)
                gameObject->SetGoState(GO_STATE_ACTIVE);
            break;
        case GO_CONS_EYE_RAMP:
        case GO_CONS_EYE_BOSS:
            if (m_auiEncounter[TYPE_THADDIUS] == DONE)
                gameObject->SetGoState(GO_STATE_ACTIVE);
            break;

        // Portals
        case GO_ARAC_PORTAL:
            if (m_auiEncounter[TYPE_MAEXXNA] == DONE)
                gameObject->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
            break;
        case GO_PLAG_PORTAL:
            if (m_auiEncounter[TYPE_LOATHEB] == DONE)
                gameObject->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
            break;
        case GO_MILI_PORTAL:
            if (m_auiEncounter[TYPE_FOUR_HORSEMEN] == DONE)
                gameObject->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
            break;
        case GO_CONS_PORTAL:
            if (m_auiEncounter[TYPE_THADDIUS] == DONE)
                gameObject->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT);
            break;

        default:
            return;
    }
    m_goEntryGuidStore[gameObject->GetEntry()] = gameObject->GetObjectGuid();
}

static uint32 GetGothikSoulSpell(uint32 entry)
{
    switch (entry)
    {
        case NPC_UNREL_TRAINEE:      return SPELL_A_TO_ANCHOR_1;
        case NPC_UNREL_DEATH_KNIGHT: return SPELL_B_TO_ANCHOR_1;
        case NPC_UNREL_RIDER:        return SPELL_C_TO_ANCHOR_1;
        default:                    return 0;
    }
}

void instance_naxxramas::OnCreatureDeath(Creature* creature)
{
    switch (creature->GetEntry())
    {
        case NPC_MOGRAINE: HandleHorsemanDeath(*creature, SPELL_SUMMON_MOGRAINE_SPIRIT); break;
        case NPC_ZELIEK: HandleHorsemanDeath(*creature, SPELL_SUMMON_ZELIEK_SPIRIT); break;
        case NPC_THANE: HandleHorsemanDeath(*creature, SPELL_SUMMON_KORTHAZZ_SPIRIT); break;
        case NPC_BLAUMEUX: HandleHorsemanDeath(*creature, SPELL_SUMMON_BLAUMEUX_SPIRIT); break;
        case NPC_CRYPT_GUARD:
            if (m_auiEncounter[TYPE_ANUB_REKHAN] == IN_PROGRESS)
                if (Creature* anub = GetSingleCreatureFromStorage(NPC_ANUB_REKHAN, true))
                    if (anub->AI())
                        anub->AI()->ReceiveAIEvent(AI_EVENT_CUSTOM_A, creature, creature, 0);
            break;
        case NPC_MR_BIGGLESWORTH:
            if (m_auiEncounter[TYPE_KELTHUZAD] != DONE)
                if (Creature* kt = GetSingleCreatureFromStorage(NPC_KELTHUZAD, true))
                    DoBroadcastText(SAY_KELTHUZAD_CAT_DIED, kt);
            break;
        case NPC_UNREL_TRAINEE:
        case NPC_UNREL_DEATH_KNIGHT:
        case NPC_UNREL_RIDER:
        case NPC_SPECT_TRAINEE:
        case NPC_SPECT_DEATH_KNIGHT:
        case NPC_SPECT_RIDER:
        case NPC_SPECT_HORSE:
        {
            if (!m_gothikAdds.erase(creature->GetObjectGuid()))
                break;

            if (uint32 const spell = GetGothikSoulSpell(creature->GetEntry()); spell && CanContinueGothikSoul(m_gothikAttempt))
            {
                SpellCastArgs args;
                args.SetScriptValue(m_gothikAttempt);
                creature->CastSpell(args, spell, TRIGGERED_OLD_TRIGGERED);
                // The first soul missile can cross the room after the gate opens.
                creature->ForcedDespawn(8000);
            }
            else
                creature->ForcedDespawn(4000);
            break;
        }
        case NPC_SOLDIER_FROZEN:
        case NPC_UNSTOPPABLE_ABOM:
        case NPC_SOUL_WEAVER:
            creature->ForcedDespawn(2000);
            break;
        default:
            break;
    }
}

void instance_naxxramas::OnCreatureEvade(Creature* creature)
{
    switch (creature->GetEntry())
    {
        case NPC_FAERLINA:
            // Normal evade preserves possession auras. Restore the worshippers' AI before linked creatures reset.
            for (ObjectGuid guid : m_faerlinaWorshippers)
                if (Creature* worshipper = instance->GetCreature(guid))
                    worshipper->BreakCharmIncoming();
            break;
        case NPC_MOGRAINE:
        case NPC_ZELIEK:
        case NPC_THANE:
        case NPC_BLAUMEUX:
            SetData(TYPE_FOUR_HORSEMEN, FAIL);
            break;
    }
}

void instance_naxxramas::OnCreatureRespawn(Creature* creature)
{
    switch (creature->GetEntry())
    {
        case NPC_SOUL_WEAVER:
        case NPC_UNSTOPPABLE_ABOM:
        case NPC_SOLDIER_FROZEN:
            if (!creature->IsTemporarySummon())
                break;
            [[fallthrough]];
        case NPC_GUARDIAN:
        case NPC_CORPSE_SCARAB:
            creature->SetInCombatWithZone();
            break;
    }
}

bool instance_naxxramas::IsEncounterInProgress() const
{
    for (uint8 i = 0; i <= TYPE_KELTHUZAD; ++i)
    {
        if (m_auiEncounter[i] == IN_PROGRESS)
            return true;
    }

    // Some Encounters use SPECIAL while in progress
    return m_auiEncounter[TYPE_GOTHIK] == SPECIAL;
}

bool instance_naxxramas::CanSpawnCreatureGroup(uint32 groupId) const
{
    return m_auiEncounter[TYPE_HEIGAN] != DONE ||
        std::find(std::begin(heiganPassageGroups), std::end(heiganPassageGroups), groupId) == std::end(heiganPassageGroups);
}

void instance_naxxramas::HandleHorsemanDeath(Creature& horseman, uint32 spiritSpell)
{
    if (GetData(TYPE_FOUR_HORSEMEN) != IN_PROGRESS ||
        !m_deadHorsemen.emplace(horseman.GetEntry(), horseman.GetDbGuid()).second)
        return;

    if (m_deadHorsemen.size() == std::size(horsemenEntries))
        SetData(TYPE_FOUR_HORSEMEN, DONE);
    else
        horseman.CastSpell(nullptr, spiritSpell, TRIGGERED_OLD_TRIGGERED);
}

void instance_naxxramas::DespawnHorsemenSummons()
{
    GuidSet summons;
    summons.swap(m_horsemenSummons);
    for (ObjectGuid guid : summons)
        if (Creature* summon = instance->GetCreature(guid); summon && !instance->IsInRemoveList(summon))
            static_cast<TemporarySpawn*>(summon)->UnSummon();
}

void instance_naxxramas::ResetHorsemen()
{
    DespawnHorsemenSummons();
    for (uint32 entry : horsemenEntries)
        if (Creature* horseman = GetSingleCreatureFromStorage(entry, true); horseman && horseman->IsAlive() && horseman->IsInCombat())
            horseman->AI()->EnterEvadeMode();

    for (auto const& [entry, dbGuid] : m_deadHorsemen)
    {
        Creature* horseman = GetSingleCreatureFromStorage(entry, true);
        if (horseman && horseman->IsAlive())
            continue;

        if (horseman && !horseman->IsUsingNewSpawningSystem())
            horseman->Respawn();
        else if (dbGuid)
        {
            if (horseman)
                horseman->RemoveCorpse();
            // Let the old corpse leave the map before recreating a spawn-managed knight.
            instance->GetSpawnManager().RespawnCreature(dbGuid, 1);
        }
    }
    m_deadHorsemen.clear();
}

void instance_naxxramas::HandleGrobbulusSummon(Creature& summon)
{
    if (!summon.IsTemporarySummon() ||
        (summon.GetEntry() != NPC_FALLOUT_SLIME && summon.GetEntry() != NPC_GROBBULUS_CLOUD))
        return;

    if (GetData(TYPE_GROBBULUS) != IN_PROGRESS)
    {
        static_cast<TemporarySpawn&>(summon).UnSummon();
        return;
    }

    if (m_grobbulusSummons.insert(summon.GetObjectGuid()).second && summon.GetEntry() == NPC_FALLOUT_SLIME)
        summon.SetInCombatWithZone();
}

void instance_naxxramas::CleanUpGrobbulus()
{
    for (auto const& reference : instance->GetPlayers())
        reference.getSource()->RemoveAurasDueToSpell(SPELL_MUTATING_INJECTION);

    GuidSet summons;
    summons.swap(m_grobbulusSummons);
    for (ObjectGuid guid : summons)
        if (Creature* summon = instance->GetCreature(guid); summon && !instance->IsInRemoveList(summon))
            static_cast<TemporarySpawn*>(summon)->UnSummon();
}

void instance_naxxramas::ResetThaddiusEncounter()
{
    for (auto const& reference : instance->GetPlayers())
        if (Player* player = reference.getSource())
            ClearThaddiusCharges(*player);

    for (uint32 entry : {NPC_STALAGG, NPC_FEUGEN})
        if (Creature* add = GetSingleCreatureFromStorage(entry, true))
        {
            add->SetRespawnDelay(30s, true);
            add->ForcedDespawn();
        }

    for (ObjectGuid guid : m_thaddiusTeslaCoils)
        if (Creature* coil = instance->GetCreature(guid))
        {
            coil->SetRespawnDelay(30s, true);
            coil->ForcedDespawn();
        }

    SetThaddiusCoilsOverloaded(false);
}

void instance_naxxramas::SetData(uint32 type, uint32 data)
{
    switch (type)
    {
        case TYPE_ANUB_REKHAN:
            m_auiEncounter[type] = data;
            if (GameObject* door = GetSingleGameObjectFromStorage(GO_ARAC_ANUB_DOOR))
                SetAnubEntranceState(door, data);
            if (GameObject* gate = GetSingleGameObjectFromStorage(GO_ARAC_ANUB_GATE))
                gate->SetGoState(data == DONE ? GO_STATE_ACTIVE : GO_STATE_READY);
            break;
        case TYPE_FAERLINA:
            m_auiEncounter[type] = data;
            for (uint32 entry : {GO_ARAC_FAER_WEB, GO_ARAC_FAER_DOOR, GO_ARAC_MAEX_OUTER_DOOR})
                if (GameObject* door = GetSingleGameObjectFromStorage(entry))
                    SetFaerlinaDoorState(door, data);
            if (GameObject* door = GetSingleGameObjectFromStorage(GO_ARAC_MAEX_INNER_DOOR))
                SetMaexxnaEntranceState(door, data, m_auiEncounter[TYPE_MAEXXNA]);
            break;
        case TYPE_MAEXXNA:
        {
            bool const newlyCompleted = data == DONE && m_auiEncounter[type] != DONE;
            m_auiEncounter[type] = data;
            if (GameObject* door = GetSingleGameObjectFromStorage(GO_ARAC_MAEX_INNER_DOOR))
                SetMaexxnaEntranceState(door, m_auiEncounter[TYPE_FAERLINA], data);
            if (newlyCompleted)
            {
                DoUseDoorOrButton(GO_ARAC_EYE_RAMP);
                DoUseDoorOrButton(GO_ARAC_EYE_BOSS);
                DoRespawnGameObject(GO_ARAC_PORTAL, 30 * MINUTE);
                DoToggleGameObjectFlags(GO_ARAC_PORTAL, GO_FLAG_NO_INTERACT, false);
                m_tauntTimer = 5000;
            }
            break;
        }
        case TYPE_NOTH:
            m_auiEncounter[type] = data;
            if (GameObject* entrance = GetSingleGameObjectFromStorage(GO_PLAG_NOTH_ENTRY_DOOR))
                SetEncounterDoorState(entrance, data != IN_PROGRESS);
            if (GameObject* exit = GetSingleGameObjectFromStorage(GO_PLAG_NOTH_EXIT_DOOR))
                SetEncounterDoorState(exit, data == DONE);
            if (m_auiEncounter[TYPE_HEIGAN] != IN_PROGRESS)
                if (GameObject* heiganEntrance = GetSingleGameObjectFromStorage(GO_PLAG_HEIG_ENTRY_DOOR))
                    SetEncounterDoorState(heiganEntrance, data == DONE);
            break;
        case TYPE_HEIGAN:
            m_auiEncounter[type] = data;
            // Open the entrance door on encounter win or failure (we specifically set the GOState to avoid issue in case encounter is reset before gate is closed in Heigan script)
            if (data == DONE || data == FAIL)
            {
                if (GameObject* door = GetSingleGameObjectFromStorage(GO_PLAG_HEIG_ENTRY_DOOR))
                    door->SetGoState(GO_STATE_ACTIVE);
            }
            if (GameObject* hallwayExit = GetSingleGameObjectFromStorage(GO_PLAG_HEIG_EXIT_HALLWAY))
                hallwayExit->SetGoState(data == DONE ? GO_STATE_ACTIVE : GO_STATE_READY);
            if (GameObject* loathebEntrance = GetSingleGameObjectFromStorage(GO_PLAG_LOAT_DOOR))
                SetEncounterDoorState(loathebEntrance, data == DONE && m_auiEncounter[TYPE_LOATHEB] != IN_PROGRESS);
            if (data == DONE)
                for (uint32 groupId : heiganPassageGroups)
                    if (SpawnGroup* group = instance->GetSpawnManager().GetSpawnGroup(groupId))
                        group->Despawn(0, 1);
            break;
        case TYPE_LOATHEB:
        {
            bool const newlyCompleted = data == DONE && m_auiEncounter[type] != DONE;
            m_auiEncounter[type] = data;
            if (GameObject* door = GetSingleGameObjectFromStorage(GO_PLAG_LOAT_DOOR))
                SetEncounterDoorState(door, m_auiEncounter[TYPE_HEIGAN] == DONE && data != IN_PROGRESS);
            if (newlyCompleted)
            {
                DoUseDoorOrButton(GO_PLAG_EYE_RAMP);
                DoUseDoorOrButton(GO_PLAG_EYE_BOSS);
                DoRespawnGameObject(GO_PLAG_PORTAL, 30 * MINUTE);
                DoToggleGameObjectFlags(GO_PLAG_PORTAL, GO_FLAG_NO_INTERACT, false);
                m_tauntTimer = 5000;
            }
            break;
        }
        case TYPE_RAZUVIOUS:
            m_auiEncounter[type] = data;
            if (GameObject* gate = GetSingleGameObjectFromStorage(GO_MILI_GOTH_ENTRY_GATE))
                SetGothikEntranceState(gate, data, m_auiEncounter[TYPE_GOTHIK]);
            break;
        case TYPE_GOTHIK:
        {
            uint32 const previous = m_auiEncounter[type];
            if (data == IN_PROGRESS && previous != IN_PROGRESS)
                ++m_gothikAttempt;
            m_auiEncounter[type] = data;
            if (GameObject* gate = GetSingleGameObjectFromStorage(GO_MILI_GOTH_ENTRY_GATE))
                SetGothikEntranceState(gate, m_auiEncounter[TYPE_RAZUVIOUS], data);
            if (GameObject* gate = GetSingleGameObjectFromStorage(GO_MILI_GOTH_COMBAT_GATE))
                SetEncounterDoorState(gate, data != IN_PROGRESS);
            if (GameObject* gate = GetSingleGameObjectFromStorage(GO_MILI_GOTH_EXIT_GATE))
                SetEncounterDoorState(gate, data == DONE);
            UpdateHorsemenDoor();

            if (data == FAIL)
            {
                StopGothikWaves();
                GuidSet adds;
                adds.swap(m_gothikAdds);
                for (ObjectGuid guid : adds)
                    if (Creature* add = instance->GetCreature(guid); add && add->IsTemporarySummon() && !instance->IsInRemoveList(add))
                        static_cast<TemporarySpawn*>(add)->UnSummon();
            }
            if (data != previous && (data == SPECIAL || data == DONE))
            {
                for (ObjectGuid guid : m_gothikAdds)
                    if (Creature* add = instance->GetCreature(guid))
                        EngageGothikAdd(*add);

                if (data == DONE)
                {
                    StopGothikWaves();
                    StartNextDialogueText(NPC_THANE);
                }
            }
            break;
        }
        case TYPE_FOUR_HORSEMEN:
        {
            uint32 const previous = m_auiEncounter[type];
            if (previous == data || previous == DONE ||
                (data == FAIL && previous != IN_PROGRESS) ||
                (data == DONE && (previous != IN_PROGRESS || m_deadHorsemen.size() != std::size(horsemenEntries))))
                return;

            m_auiEncounter[type] = data;
            UpdateHorsemenDoor();
            if (data == FAIL)
                ResetHorsemen();
            else if (data == DONE)
            {
                DespawnHorsemenSummons();
                m_deadHorsemen.clear();
                for (uint32 entry : {GO_MILI_EYE_RAMP, GO_MILI_EYE_BOSS})
                    if (GameObject* eye = GetSingleGameObjectFromStorage(entry, true))
                        eye->SetGoState(GO_STATE_ACTIVE);
                DoRespawnGameObject(GO_MILI_PORTAL, 30 * MINUTE);
                DoToggleGameObjectFlags(GO_MILI_PORTAL, GO_FLAG_NO_INTERACT, false);
                DoRespawnGameObject(GO_CHEST_HORSEMEN_NORM, 30 * MINUTE);
                m_tauntTimer = 5000;
            }
            break;
        }
        case TYPE_PATCHWERK:
            if (m_auiEncounter[type] == data || m_auiEncounter[type] == DONE)
                return;

            m_auiEncounter[type] = data;
            if (GameObject* exit = GetSingleGameObjectFromStorage(GO_CONS_PATH_EXIT_DOOR, true))
                SetEncounterDoorState(exit, data == DONE);
            break;
        case TYPE_GROBBULUS:
            if (m_auiEncounter[type] == data || m_auiEncounter[type] == DONE)
                return;

            m_auiEncounter[type] = data;
            if (data == FAIL || data == DONE)
                CleanUpGrobbulus();
            break;
        case TYPE_GLUTH:
            if (m_auiEncounter[type] == data || m_auiEncounter[type] == DONE)
                return;

            m_auiEncounter[type] = data;
            UpdateGluthDoors();
            break;
        case TYPE_THADDIUS:
            if (m_auiEncounter[type] == data || m_auiEncounter[type] == DONE)
                return;

            m_auiEncounter[type] = data;
            if (data == FAIL)
                ResetThaddiusEncounter();
            UpdateGluthDoors();
            if (data == DONE)
            {
                SetThaddiusCoilsOverloaded(true);
                DoUseDoorOrButton(GO_CONS_EYE_RAMP);
                DoUseDoorOrButton(GO_CONS_EYE_BOSS);
                DoRespawnGameObject(GO_CONS_PORTAL, 30 * MINUTE);
                DoToggleGameObjectFlags(GO_CONS_PORTAL, GO_FLAG_NO_INTERACT, false);
                m_tauntTimer = 5000;
            }
            break;
        case TYPE_SAPPHIRON:
            if (m_auiEncounter[type] == data || m_auiEncounter[type] == DONE)
                return;

            m_auiEncounter[type] = data;
            m_sapphironSpawnTimer = data == SPECIAL ? 22 * IN_MILLISECONDS : 0;
            UpdateSapphironDoor();
            if (data == DONE || data == FAIL)
                for (auto const& reference : instance->GetPlayers())
                    if (Player* player = reference.getSource())
                        ClearSapphironAuras(*player);

            if (data == DONE)
                StartNextDialogueText(NPC_KELTHUZAD);
            break;
        case TYPE_KELTHUZAD:
            if (m_auiEncounter[type] == data || m_auiEncounter[type] == DONE)
                return;

            m_auiEncounter[type] = data;
            m_despawnKTTriggerTimer = data == IN_PROGRESS ? 5 * IN_MILLISECONDS : 0;
            UpdateKelThuzadObjects();
            if (data == DONE || data == FAIL)
                for (auto const& reference : instance->GetPlayers())
                    if (Player* player = reference.getSource())
                        ClearKelThuzadAuras(*player);
            break;
    }

    if (data == DONE || (data == SPECIAL && type == TYPE_SAPPHIRON))
    {
        OUT_SAVE_INST_DATA;

        uint32 const sapphiron = GetData(TYPE_SAPPHIRON);
        uint32 const savedSapphiron = sapphiron == FAIL || sapphiron == IN_PROGRESS ? SPECIAL : sapphiron;
        std::ostringstream saveStream;
        saveStream << m_auiEncounter[0] << " " << m_auiEncounter[1] << " " << m_auiEncounter[2] << " "
                   << m_auiEncounter[3] << " " << m_auiEncounter[4] << " " << m_auiEncounter[5] << " "
                   << m_auiEncounter[6] << " " << m_auiEncounter[7] << " " << m_auiEncounter[8] << " "
                   << m_auiEncounter[9] << " " << m_auiEncounter[10] << " " << m_auiEncounter[11] << " "
                   << m_auiEncounter[12] << " " << savedSapphiron << " " << m_auiEncounter[14] << " " << m_auiEncounter[15];

        m_strInstData = saveStream.str();

        SaveToDB();
        OUT_SAVE_INST_DATA_COMPLETE;
    }
}

void instance_naxxramas::Load(const char* chrIn)
{
    if (!chrIn)
    {
        OUT_LOAD_INST_DATA_FAIL;
        return;
    }

    OUT_LOAD_INST_DATA(chrIn);

    std::istringstream loadStream(chrIn);
    loadStream >> m_auiEncounter[0] >> m_auiEncounter[1] >> m_auiEncounter[2] >> m_auiEncounter[3]
               >> m_auiEncounter[4] >> m_auiEncounter[5] >> m_auiEncounter[6] >> m_auiEncounter[7]
               >> m_auiEncounter[8] >> m_auiEncounter[9] >> m_auiEncounter[10] >> m_auiEncounter[11]
               >> m_auiEncounter[12] >> m_auiEncounter[13] >> m_auiEncounter[14] >> m_auiEncounter[15];

    if (GetData(TYPE_SAPPHIRON) == IN_PROGRESS || GetData(TYPE_SAPPHIRON) == FAIL)
        m_auiEncounter[TYPE_SAPPHIRON] = SPECIAL;

    for (uint32& i : m_auiEncounter)
    {
        if (i == IN_PROGRESS)
            i = NOT_STARTED;
    }

    if (m_auiEncounter[TYPE_GOTHIK] == SPECIAL)
        m_auiEncounter[TYPE_GOTHIK] = NOT_STARTED;

    UpdateHorsemenDoor();
    UpdateGluthDoors();
    UpdateSapphironDoor();
    // Map loads the save before its persistent state and spawn manager are ready.
    m_restoreKelThuzadObjectsOnEnter = true;
    SetThaddiusCoilsOverloaded(GetData(TYPE_THADDIUS) == DONE);
    if (GameObject* exit = GetSingleGameObjectFromStorage(GO_CONS_PATH_EXIT_DOOR, true))
        SetEncounterDoorState(exit, m_auiEncounter[TYPE_PATCHWERK] == DONE);
    OUT_LOAD_INST_DATA_COMPLETE;
}

std::vector<InstanceEventReset> instance_naxxramas::GetResettableEvents() const
{
    return {{TYPE_FOUR_HORSEMEN, "The Four Horsemen",
        {NPC_MOGRAINE, NPC_ZELIEK, NPC_THANE, NPC_BLAUMEUX}, GO_CHEST_HORSEMEN_NORM, {59450}}};
}

bool instance_naxxramas::GetEventResetData(uint32 eventId, std::string& data) const
{
    if (eventId != TYPE_FOUR_HORSEMEN || GetData(TYPE_FOUR_HORSEMEN) == IN_PROGRESS)
        return false;
    std::ostringstream out;
    for (uint32 i = 0; i < MAX_ENCOUNTER; ++i)
    {
        if (i) out << ' ';
        out << (i == TYPE_FOUR_HORSEMEN ? uint32(NOT_STARTED) : m_auiEncounter[i]);
    }
    data = out.str();
    return true;
}

void instance_naxxramas::ApplyEventReset(uint32 eventId, std::string const& data)
{
    if (eventId != TYPE_FOUR_HORSEMEN)
        return;
    m_auiEncounter[TYPE_FOUR_HORSEMEN] = NOT_STARTED;
    m_deadHorsemen.clear();
    m_horsemenTauntTimer = 30 * IN_MILLISECONDS;
    m_tauntTimer = 0;
    m_strInstData = data;
    ResetEventRewardGameObject(GO_CHEST_HORSEMEN_NORM);
    ResetEventRewardGameObject(GO_MILI_PORTAL);
    for (uint32 entry : {GO_MILI_EYE_RAMP, GO_MILI_EYE_BOSS})
        if (GameObject* eye = GetSingleGameObjectFromStorage(entry, true))
            eye->SetGoState(GO_STATE_READY);
    UpdateHorsemenDoor();
    DespawnHorsemenSummons();
    for (auto const& reference : instance->GetPlayers())
        for (uint32 spell : {28832u, 28833u, 28834u, 28835u})
            reference.getSource()->RemoveAurasDueToSpell(spell);
}

bool instance_naxxramas::GetBossLootReward(uint32 bossEntry, BossLootReward& reward) const
{
    switch (bossEntry)
    {
        case NPC_MOGRAINE:
        case NPC_ZELIEK:
        case NPC_THANE:
        case NPC_BLAUMEUX:
            reward.gameObjectEntry = GO_CHEST_HORSEMEN_NORM;
            reward.completed = GetData(TYPE_FOUR_HORSEMEN) == DONE;
            return true;
        default:
            return false;
    }
}

uint32 instance_naxxramas::GetData(uint32 type) const
{
    if (type < MAX_ENCOUNTER)
        return m_auiEncounter[type];

    return 0;
}

void instance_naxxramas::Update(uint32 diff)
{
    // A delayed spell may create a zone after the attempt has already ended.
    if (!m_horsemenSummons.empty() && GetData(TYPE_FOUR_HORSEMEN) != IN_PROGRESS)
        DespawnHorsemenSummons();

    // Handle the continuous spawning of Living Poison blobs in Patchwerk corridor
    if (m_livingPoisonTimer)
    {
        if (m_livingPoisonTimer <= diff)
        {
            if (Creature* trigger = GetSingleCreatureFromStorage(NPC_NAXXRAMAS_TRIGGER))
            {
                // Spawn 3 living poisons every 5 secs and make them cross the corridor and then despawn, for ever and ever
                for (uint8 i = 0; i < 3; i++)
                    if (Creature* poison = trigger->SummonCreature(NPC_LIVING_POISON, livingPoisonPositions[i].x, livingPoisonPositions[i].y, livingPoisonPositions[i].z, livingPoisonPositions[i].o, TEMPSPAWN_DEAD_DESPAWN, 0))
                    {
                        poison->GetMotionMaster()->MovePoint(0, livingPoisonPositions[i + 3].x, livingPoisonPositions[i + 3].y, livingPoisonPositions[i + 3].z);
                        poison->ForcedDespawn(15000);
                    }
            }
            m_livingPoisonTimer = 5000;
        }
        else
            m_livingPoisonTimer -= diff;
    }

    if (m_despawnKTTriggerTimer)
    {
        if (m_despawnKTTriggerTimer <= diff)
        {
            m_despawnKTTriggerTimer = 0;
            UpdateKelThuzadObjects();
        }
        else
            m_despawnKTTriggerTimer -= diff;
    }

    if (m_screamsTimer && m_auiEncounter[TYPE_THADDIUS] != DONE)
    {
        if (m_screamsTimer <= diff)
        {
            if (Player* player = GetPlayerInMap())
                player->GetMap()->PlayDirectSoundToMap(SOUND_SCREAM1 + urand(0, 3));
            m_screamsTimer = (2 * MINUTE + urand(0, 30)) * IN_MILLISECONDS;
        }
        else
            m_screamsTimer -= diff;
    }

    if (m_tauntTimer)
    {
        if (m_tauntTimer <= diff)
        {
            DoTaunt();
            m_tauntTimer = 0;
        }
        else
            m_tauntTimer -= diff;
    }

    if (m_auiEncounter[TYPE_FOUR_HORSEMEN] == NOT_STARTED)
    {
        if (m_horsemenTauntTimer <= diff)
        {
            uint32 horsemenEntry = 0;
            int32 textId = 0;
            switch (urand(0, 3))
            {
                case 0:
                    horsemenEntry = NPC_BLAUMEUX;
                    textId = SAY_BLAU_TAUNT3;
                    break;
                case 1:
                    horsemenEntry = NPC_THANE;
                    textId = SAY_KORT_TAUNT3;
                    break;
                case 2:
                    horsemenEntry = NPC_MOGRAINE;
                    textId = SAY_MORG_TAUNT3;
                    break;
                case 3:
                    horsemenEntry = NPC_ZELIEK;
                    textId = SAY_ZELI_TAUNT3;
                    break;
            }
            if (Creature* horseman = GetSingleCreatureFromStorage(horsemenEntry, true))
                DoBroadcastText(textId, horseman);
            m_horsemenTauntTimer = urand(30, 40) * MINUTE * IN_MILLISECONDS;
        }
        else
            m_horsemenTauntTimer -= diff;
    }

    if (m_sapphironSpawnTimer)
    {
        if (m_sapphironSpawnTimer <= diff)
            UpdateSapphironSpawn(GetPlayerInMap());
        else
            m_sapphironSpawnTimer -= diff;
    }

    DialogueUpdate(diff);
}

bool instance_naxxramas::IsInRightSideGothikArea(Unit const& unit)
{
    if (GameObject* combatGate = GetSingleGameObjectFromStorage(GO_MILI_GOTH_COMBAT_GATE))
        return unit.GetPositionY() <= combatGate->GetPositionY();

    return unit.GetPositionY() <= -3360.78f;
}

GothikSide instance_naxxramas::GetGothikPlayerSide(Player const& player)
{
    if (!player.IsAlive() || !player.IsInWorld() || player.IsGameMaster())
        return GothikSide::Outside;

    // Exclude the approach and exit corridors, the balcony and the floor above.
    if (player.GetPositionX() < 2633.f || player.GetPositionX() > 2751.f ||
        player.GetPositionY() < -3437.f || player.GetPositionY() > -3302.f ||
        player.GetPositionZ() < 264.f || player.GetPositionZ() > 277.f)
        return GothikSide::Outside;

    return IsInRightSideGothikArea(player) ? GothikSide::Living : GothikSide::Spectral;
}

void instance_naxxramas::EngageGothikAdd(Creature& add)
{
    uint32 const state = m_auiEncounter[TYPE_GOTHIK];
    if (!add.IsAlive() || !add.AI() || (state != IN_PROGRESS && state != SPECIAL && state != DONE))
        return;

    GothikSide const addSide = IsInRightSideGothikArea(add) ? GothikSide::Living : GothikSide::Spectral;
    Player* nearest = nullptr;
    float nearestDistance = 0.f;

    for (auto const& playerRef : instance->GetPlayers())
    {
        Player* player = playerRef.getSource();
        if (!player)
            continue;
        GothikSide const side = GetGothikPlayerSide(*player);
        if (side == GothikSide::Outside || (state == IN_PROGRESS && side != addSide) || !add.CanAttack(player))
            continue;

        float const distance = add.GetDistance(player);
        if (!nearest || distance < nearestDistance)
        {
            nearest = player;
            nearestDistance = distance;
        }
    }

    if (nearest && nearest != add.GetVictim())
        add.AI()->AttackStart(nearest);
}

void instance_naxxramas::StopGothikWaves()
{
    for (ObjectGuid guid : m_gothikTriggerList)
    {
        if (Creature* trigger = instance->GetCreature(guid))
        {
            trigger->RemoveAurasDueToSpell(SPELL_SUMMON_TRAINEE_PERIODIC);
            trigger->RemoveAurasDueToSpell(SPELL_SUMMON_KNIGHT_PERIODIC);
            trigger->RemoveAurasDueToSpell(SPELL_SUMMON_MOUNTED_KNIGHT_PERIODIC);
        }
    }
}

bool instance_naxxramas::CanContinueGothikSoul(uint64 attempt) const
{
    uint32 const state = m_auiEncounter[TYPE_GOTHIK];
    return attempt && attempt == m_gothikAttempt && (state == IN_PROGRESS || state == SPECIAL || state == DONE);
}

void instance_naxxramas::DoTaunt()
{
    if (m_auiEncounter[TYPE_KELTHUZAD] != DONE)
    {
        uint8 wingsCleared = 0;

        if (m_auiEncounter[TYPE_MAEXXNA] == DONE)
            ++wingsCleared;

        if (m_auiEncounter[TYPE_LOATHEB] == DONE)
            ++wingsCleared;

        if (m_auiEncounter[TYPE_FOUR_HORSEMEN] == DONE)
            ++wingsCleared;

        if (m_auiEncounter[TYPE_THADDIUS] == DONE)
            ++wingsCleared;

        int32 textId = 0;;
        switch (wingsCleared)
        {
            case 1: textId = SAY_KELTHUZAD_TAUNT1; break;
            case 2: textId = SAY_KELTHUZAD_TAUNT2; break;
            case 3: textId = SAY_KELTHUZAD_TAUNT3; break;
            case 4: textId = SAY_KELTHUZAD_TAUNT4; break;
            default:
                break;
        }
        if (textId)
            if (Creature* kt = GetSingleCreatureFromStorage(NPC_KELTHUZAD, true))
                DoBroadcastText(textId, kt);
    }
}

bool instance_naxxramas::DoHandleEvent(uint32 eventId)
{
    switch (eventId)
    {
        case EVENT_ID_DECIMATE:
            // Gluth owns the follow and devour actions, including on worlds with the old event rows.
            return true;
        case EVENT_CLEAR_SHACKLES:
        case EVENT_GUARDIAN_SHACKLE:
            // Compatibility with worlds that still have the old guardian events bound.
            return true;
        default:
            break;
    }
    return false;
}

static const Position gargoyleResetCoords = {2963.f, -3476.f, 297.6f, 0.0};

enum
{
    SAY_GARGOYLE_NOISE      = 10755, // %s emits a strange noise.

    SPELL_STONEFORM         = 29154,
    SPELL_STEALTH_DETECTION = 18950,
    SPELL_STONESKIN         = 28995,
    SPELL_ACID_VOLLEY       = 29325,
};

struct npc_stoneskin_gargoyleAI : public ScriptedAI
{
    npc_stoneskin_gargoyleAI(Creature* creature) : ScriptedAI(creature)
    {
        m_creature->GetCombatManager().SetLeashingCheck([&](Unit*, float x, float y, float z)
        {
            return x > gargoyleResetCoords.x && y > gargoyleResetCoords.y && z > gargoyleResetCoords.z;
        });
        Reset();
    }

    uint32 acidVolleyTimer;
    bool canCastVolley;

    void Reset() override
    {
        acidVolleyTimer = 4000;
        canCastVolley = false;
        TryStoneForm();

        DoCastSpellIfCan(nullptr, SPELL_STEALTH_DETECTION, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void TryStoneForm()
    {
        if (m_creature->GetDefaultMovementType() == IDLE_MOTION_TYPE)
        {
            if (DoCastSpellIfCan(nullptr, SPELL_STONEFORM, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT) == CAST_OK)
            {
                m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
                m_creature->SetImmuneToPlayer(true);
            }
        }
    }

    void JustReachedHome() override
    {
        TryStoneForm();
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (m_creature->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE))
        {
            if (who->IsPlayer()
                && !m_creature->IsInCombat()
                && m_creature->IsWithinDistInMap(who, 17.0f)
                && !who->HasAuraType(SPELL_AURA_FEIGN_DEATH)
                && m_creature->IsWithinLOSInMap(who))
            {
                AttackStart(who);
            }
        }
        else
            ScriptedAI::MoveInLineOfSight(who);
    }

    void Aggro(Unit*) override
    {
        if (m_creature->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_SPAWNING))
        {
            m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
            m_creature->SetImmuneToPlayer(false);
        }

        // All Stoneskin Gargoyles cast Acid Volley but the first one encountered
        float respawnX, respawnY, respawnZ;
        m_creature->GetRespawnCoord(respawnX, respawnY, respawnZ);
        if (m_creature->GetDefaultMovementType() == IDLE_MOTION_TYPE || respawnZ < gargoyleResetCoords.z)
            canCastVolley = true;
    }

    void UpdateAI(uint32 const diff) override
    {
        if (!m_creature->SelectHostileTarget() || !m_creature->GetVictim())
            return;

        // Stoneskin at 30% HP
        if (m_creature->GetHealthPercent() < 30.0f && !m_creature->HasAura(SPELL_STONESKIN))
        {
            if (DoCastSpellIfCan(m_creature, SPELL_STONESKIN) == CAST_OK)
                DoBroadcastText(SAY_GARGOYLE_NOISE, m_creature);
        }

        // Acid Volley
        if (canCastVolley)
        {
            if (acidVolleyTimer < diff)
            {
                if (DoCastSpellIfCan(m_creature, SPELL_ACID_VOLLEY) == CAST_OK)
                    acidVolleyTimer = 8000;
            }
            else
                acidVolleyTimer -= diff;
        }

        DoMeleeAttackIfReady();
    }
};

/*###################
#   npc_living_poison
###################*/

struct npc_living_poisonAI : public ScriptedAI
{
    npc_living_poisonAI(Creature* creature) : ScriptedAI(creature) { Reset(); }

    void Reset() override
    {
        SetMeleeEnabled(false);
    }

    // Any time a player comes close to the Living Poison, it will explode and kill itself while doing heavy AoE damage to the player
    void MoveInLineOfSight(Unit* who) override
    {
        if (m_creature->GetDistance2d(who->GetPositionX(), who->GetPositionY(), DIST_CALC_BOUNDING_RADIUS) > 4.0f)
            return;

        DoCastSpellIfCan(m_creature, SPELL_EXPLODE, CAST_TRIGGERED);
    }

    void AttackStart(Unit* /*who*/) override {}
};

bool instance_naxxramas::DoHandleAreaTrigger(Player* player, AreaTriggerEntry const* areaTrigger)
{
    if (areaTrigger->id == AREATRIGGER_KELTHUZAD)
    {
        if (GetData(TYPE_SAPPHIRON) == DONE && (GetData(TYPE_KELTHUZAD) == NOT_STARTED || GetData(TYPE_KELTHUZAD) == FAIL))
            if (Creature* kelthuzad = GetSingleCreatureFromStorage(NPC_KELTHUZAD, true); kelthuzad && kelthuzad->AI())
                kelthuzad->AI()->ReceiveAIEvent(AI_EVENT_CUSTOM_A, player, player, 0);
    }

    if (areaTrigger->id == AREATRIGGER_FAERLINA_INTRO)
    {
        if (GetData(TYPE_FAERLINA) != NOT_STARTED)
            return false;
        if (!isFaerlinaIntroDone)
            StartNextDialogueText(SAY_FAERLINA_INTRO);
    }

    if (areaTrigger->id == AREATRIGGER_THADDIUS_DOOR)
    {
        if (GetData(TYPE_THADDIUS) == NOT_STARTED)
        {
            if (Creature* thaddius = GetSingleCreatureFromStorage(NPC_THADDIUS))
            {
                SetData(TYPE_THADDIUS, SPECIAL);
                DoBroadcastText(SAY_THADDIUS_GREET, thaddius);
            }
        }
    }

    if (areaTrigger->id == AREATRIGGER_FROSTWYRM_TELE)
    {
        // Area trigger handles teleport in DB. Here we only need to check if all the end wing encounters are done
        if (GetData(TYPE_THADDIUS) != DONE || GetData(TYPE_LOATHEB) != DONE || GetData(TYPE_MAEXXNA) != DONE ||
                GetData(TYPE_FOUR_HORSEMEN) != DONE)
            return true;
    }

    return false;
}

bool AreaTrigger_at_naxxramas(Player* player, AreaTriggerEntry const* areaTrigger)
{
    if (player->IsGameMaster() || !player->IsAlive())
        return false;

    if (auto* instance = (instance_naxxramas*)player->GetInstanceData())
        return instance->DoHandleAreaTrigger(player, areaTrigger);

    return false;
}

bool ProcessEventId_naxxramas(uint32 eventId, Object* source, Object* /*target*/, bool /*isStart*/)
{
    if (auto* instance = (instance_naxxramas*)((Creature*)source)->GetInstanceData())
        return instance->DoHandleEvent(eventId);

    return false;
}

void AddSC_instance_naxxramas()
{
    Script* newScript = new Script;
    newScript->Name = "instance_naxxramas";
    newScript->GetInstanceData = &GetNewInstanceScript<instance_naxxramas>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "npc_stoneskin_gargoyle";
    newScript->GetAI = &GetNewAIInstance<npc_stoneskin_gargoyleAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "npc_living_poison";
    newScript->GetAI = &GetNewAIInstance<npc_living_poisonAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "at_naxxramas";
    newScript->pAreaTrigger = &AreaTrigger_at_naxxramas;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "event_naxxramas";
    newScript->pProcessEventId = &ProcessEventId_naxxramas;
    newScript->RegisterSelf();
}
