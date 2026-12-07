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
SDName: Boss_Cthun
SD%Complete: 95
SDComment: Transform spell has some minor core issues.
SDCategory: Temple of Ahn'Qiraj
EndScriptData

*/

#include "AI/ScriptDevAI/base/CombatAI.h"
#include "AI/ScriptDevAI/include/sc_common.h"
#include "temple_of_ahnqiraj.h"

enum
{
    EMOTE_WEAKENED                  = 11476,

    // ***** Phase 1 ********
    SPELL_EYE_BEAM                  = 26134,
    SPELL_EYE_BEAM_INIT             = 32950,                // Cast three times on victim at encounter start, then replaced by spell 26134 on random targets
    SPELL_DARK_GLARE                = 26029,
    SPELL_ROTATE_TRIGGER            = 26137,                // phase switch spell - triggers 26009 or 26136. These trigger the Dark Glare spell - 26029
    SPELL_ROTATE_360_LEFT           = 26009,
    SPELL_ROTATE_360_RIGHT          = 26136,

    SPELL_SUMMON_HOOK_TENTACLES_1   = 26397,                // Periodically triggers spell 26398 which cast spell 26140 to summon NPC 15725
    SPELL_SUMMON_HOOK_TENTACLES_2   = 26398,
    SPELL_SUMMON_HOOK_TENTACLE      = 26140,                // Summon NPC 15725

    SPELL_SUMMON_EYE_TENTACLES      = 26152,
    SPELL_SUMMON_EYE_TENTACLE_1     = 26144,
    SPELL_SUMMON_EYE_TENTACLE_2     = 26145,
    SPELL_SUMMON_EYE_TENTACLE_3     = 26146,
    SPELL_SUMMON_EYE_TENTACLE_4     = 26147,
    SPELL_SUMMON_EYE_TENTACLE_5     = 26148,
    SPELL_SUMMON_EYE_TENTACLE_6     = 26149,
    SPELL_SUMMON_EYE_TENTACLE_7     = 26150,
    SPELL_SUMMON_EYE_TENTACLE_8     = 26151,

    SPELL_INVIS_AND_STEALTH_DETECT  = 18950,

    // ***** Phase 2 ******
    SPELL_CARAPACE_CTHUN            = 26156,                // Was removed from client dbcs
    SPELL_TRANSFORM                 = 26232,
    SPELL_CTHUN_VULNERABLE          = 26235,
    SPELL_SUMMON_EYE_TENTACLES_P2   = 26769,
    SPELL_GIANT_EYE_TENTACLES_1     = 26766,                // Periodically triggers 26767 that cast 26768 on random target to summon NPC 15334
    SPELL_GIANT_EYE_TENTACLES_2     = 26767,
    SPELL_SUMMON_GIANT_EYE_TENTACLE = 26768,                // Summon NPC 15334
    SPELL_SUMMON_GIANT_HOOKS_1      = 26213,                // Periodically triggers 26217 that cast 26216 on random target to summon NPC 15728
    SPELL_SUMMON_GIANT_HOOKS_2      = 26217,
    SPELL_SUMMON_GIANT_HOOK_TENTACLE= 26216,                // Summon NPC 15728
    SPELL_SUMMON_MOUTH_TENTACLES_1  = 26236,                // Periodically triggers 26237 that cast 26332 on random target to summon NPC 15910
    SPELL_SUMMON_MOUTH_TENTACLES_2  = 26237,
    SPELL_EXIT_STOMACH              = 26221,                // Summon NPC 15800 that will handle the initial knockback outside the stomach through spell 26224 (EventAI)

    NPC_WORLD_TRIGGER               = 15384,

    DISPLAY_ID_CTHUN_BODY           = 15786,                // Helper display id; This is needed in order to have the proper transform animation. ToDo: remove this when auras are fixed in core.

    AREATRIGGER_STOMACH_1           = 4033,
    AREATRIGGER_STOMACH_2           = 4034,
    MAX_FLESH_TENTACLES             = 2,
};

static const float fleshTentaclePositions[MAX_FLESH_TENTACLES][4] =
{
    { -8571.472f, 1990.2048f, -98.777855f, 1.01229095458984375f}, // Flesh Tentacles locations
    { -8525.083f, 1994.7125f, -98.255325f, 2.58308720588684082f},
};

namespace
{
instance_temple_of_ahnqiraj* GetCthunInstance(WorldObject const* object)
{
    return object ? dynamic_cast<instance_temple_of_ahnqiraj*>(object->GetInstanceData()) : nullptr;
}
}

/*######
## boss_eye_of_cthun
######*/

enum EyeCthunActions
{
    EYECTHUN_INIT_EYEBEAM,
    EYECTHUN_ACTION_MAX,
    EYECTHUN_END_DARKGLARE,
};

struct boss_eye_of_cthunAI : public CombatAI
{
    boss_eye_of_cthunAI(Creature* creature) : CombatAI(creature, EYECTHUN_ACTION_MAX), m_instance(GetCthunInstance(creature))
    {
        AddCombatAction(EYECTHUN_INIT_EYEBEAM, 1u); // immediately on first combat tick
        AddCustomAction(EYECTHUN_END_DARKGLARE, true, [&]() { HandleEndDarkGlare(); });
    }

    instance_temple_of_ahnqiraj* m_instance;

    uint8 m_eyeBeamCount;

    void Reset() override
    {
        CombatAI::Reset();

        SetMeleeEnabled(false);
        SetCombatScriptStatus(false);
        SetCombatMovement(false);

        m_eyeBeamCount = 0;
    }

    void JustRespawned() override
    {
        CombatAI::JustRespawned();
        DoCastSpellIfCan(nullptr, SPELL_INVIS_AND_STEALTH_DETECT);
    }

    void Aggro(Unit* /*who*/) override
    {
        if (!m_instance || m_instance->GetData(TYPE_CTHUN) == DONE || m_instance->GetCthunPhase() != CthunPhase::Eye)
            return;

        m_instance->SetData(TYPE_CTHUN, IN_PROGRESS);
        m_creature->SetInCombatWithZone();
        AttackClosestEnemy();

        // Start periodically summoning Eye and Claw (Hook) Tentacles
        DoCastSpellIfCan(nullptr, SPELL_SUMMON_EYE_TENTACLES, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT );
        DoCastSpellIfCan(nullptr, SPELL_SUMMON_HOOK_TENTACLES_1, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void JustDied(Unit* /*killer*/) override
    {
        if (!m_instance || m_instance->GetData(TYPE_CTHUN) != IN_PROGRESS || m_instance->GetCthunPhase() != CthunPhase::Eye)
            return;

        m_instance->SetCthunPhase(CthunPhase::Transition);
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_HOOK_TENTACLES_1);
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_EYE_TENTACLES);
        if (Creature* cthun = m_instance->GetSingleCreatureFromStorage(NPC_CTHUN, true); cthun && cthun->IsAlive())
            SendAIEvent(AI_EVENT_CUSTOM_A, m_creature, cthun);
        else
            m_instance->SetData(TYPE_CTHUN, FAIL);
    }

    void EnterEvadeMode() override
    {
        if (m_instance && m_instance->GetData(TYPE_CTHUN) == IN_PROGRESS && m_instance->GetCthunPhase() == CthunPhase::Eye)
            m_instance->SetData(TYPE_CTHUN, FAIL);
        else
            CombatAI::EnterEvadeMode();
    }

    void CorpseRemoved(uint32& respawnDelay) override
    {
        if (m_instance && m_instance->GetData(TYPE_CTHUN) == FAIL)
            respawnDelay = 60;
    }

    void JustSummoned(Creature* summoned) override
    {
        switch (summoned->GetEntry())
        {
            case NPC_CLAW_TENTACLE:
                if (Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0))
                    summoned->AI()->AttackStart(target);
                break;
        }
    }

    void HandleEndDarkGlare()
    {
        // Remove rotation auras
        m_creature->RemoveAurasDueToSpell(SPELL_ROTATE_360_LEFT);
        m_creature->RemoveAurasDueToSpell(SPELL_ROTATE_360_RIGHT);

        // Switch to Eye Beam and resume targeting
        SetCombatScriptStatus(false);
        if (m_creature->GetVictim())
            m_creature->SetTarget(m_creature->GetVictim());

        // The initial spell-list delay only applies to the pull.
        if (SpellEntry const* beam = sSpellTemplate.LookupEntry<SpellEntry>(SPELL_EYE_BEAM))
            m_creature->AddCooldown(*beam, nullptr, false, urand(2000, 3000), true);
    }

    void OnSpellCast(SpellEntry const* spellInfo, Unit* /*target*/) override
    {
        if (spellInfo->Id == SPELL_ROTATE_TRIGGER)
        {
            // We ignore targets during Dark Glare to control Eye of C'Thun's orientation ourselves in spells
            // So we need custom AI management for this sub phase
            SetCombatScriptStatus(true);
            m_creature->SetTarget(nullptr);

            // Switch to Dark Glare phase for 40 seconds
            ResetTimer(EYECTHUN_END_DARKGLARE, 40000);
        }
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case EYECTHUN_INIT_EYEBEAM:
                // The first three casts of "Eye Beam" use a specific spell that always targets Eye of C'Thun's victim
                if (DoCastSpellIfCan(m_creature->GetVictim(), SPELL_EYE_BEAM_INIT) == CAST_OK)
                {
                    ++m_eyeBeamCount;
                    if (m_eyeBeamCount == 3)
                        DisableCombatAction(action);
                    else
                        ResetCombatAction(action, urand(3000, 5000));
                }
                break;
        }

    }
};

/*######
## boss_cthun
######*/

enum CthunActions
{
    CTHUN_CLAWTENTACLEDELAY,
    CTHUN_EYETENTACLEDELAY,
    CTHUN_ACTION_MAX,
    CTHUN_EMERGE,
    CTHUN_WEAKEN,
    CTHUN_WEAKENED_END,
};

struct boss_cthunAI : public CombatAI
{
    boss_cthunAI(Creature* creature) : CombatAI(creature, CTHUN_ACTION_MAX), m_instance(GetCthunInstance(creature))
    {
        // There are 30 seconds offset between Giant Eye and Giant Claw Tentacles which are both on a 60 seconds period handled by periodic spells
        AddCombatAction(CTHUN_CLAWTENTACLEDELAY, 10000u);
        AddCombatAction(CTHUN_EYETENTACLEDELAY, 40000u);
        AddCustomAction(CTHUN_EMERGE, true, [&]() { HandleEmerge(); }, TIMER_ALWAYS);
        AddCustomAction(CTHUN_WEAKEN, true, [&]() { HandleWeaken(); });
        AddCustomAction(CTHUN_WEAKENED_END, true, [&]() { HandleEndWeaken(); });
        // Set active in order to be used during the instance progress
        m_creature->SetActiveObjectState(true);
    }

    instance_temple_of_ahnqiraj* m_instance;
    std::set<ObjectGuid> m_fleshTentacles;

    void Reset() override
    {
        CombatAI::Reset();

        m_fleshTentacles.clear();
        DisableCombatAction(CTHUN_CLAWTENTACLEDELAY);
        DisableCombatAction(CTHUN_EYETENTACLEDELAY);
        m_creature->RemoveAurasDueToSpell(SPELL_TRANSFORM);

        // Reset flags
        m_creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
        SetCombatMovement(false);
        SetMeleeEnabled(false);
        SetReactState(REACT_PASSIVE);
    }

    void ReceiveAIEvent(AIEventType eventType, Unit* /*sender*/, Unit* /*invoker*/, uint32 /*miscValue*/) override
    {
        if (eventType == AI_EVENT_CUSTOM_A && m_instance && m_instance->GetCthunPhase() == CthunPhase::Transition)
            ResetTimer(CTHUN_EMERGE, 5000);
    }

    void Aggro(Unit* /*who*/) override
    {
        if (!m_instance || m_instance->GetData(TYPE_CTHUN) != IN_PROGRESS || m_instance->GetCthunPhase() != CthunPhase::Body)
            return;

        m_creature->SetInCombatWithZone();
        AttackClosestEnemy();

        // Start periodically summoning Eye, Giant Eye and Mouth Tentacles
        DoSpawnTentacles();
    }

    void EnterEvadeMode() override
    {
        if (m_instance && m_instance->GetData(TYPE_CTHUN) == IN_PROGRESS &&
            (m_instance->GetCthunPhase() == CthunPhase::Body || m_instance->GetCthunPhase() == CthunPhase::Weakened))
            m_instance->SetData(TYPE_CTHUN, FAIL);
        else
            CombatAI::EnterEvadeMode();
    }

    void CorpseRemoved(uint32& respawnDelay) override
    {
        if (m_instance && m_instance->GetData(TYPE_CTHUN) == FAIL)
            respawnDelay = 60;
    }

    void JustDied(Unit* /*killer*/) override
    {
        m_creature->SetActiveObjectState(false);


        if (m_instance && (m_instance->GetCthunPhase() == CthunPhase::Body || m_instance->GetCthunPhase() == CthunPhase::Weakened))
            m_instance->SetData(TYPE_CTHUN, DONE);
    }

    void JustSummoned(Creature* summoned) override
    {
        if (summoned->GetEntry() == NPC_FLESH_TENTACLE)
            m_fleshTentacles.insert(summoned->GetObjectGuid());
    }

    void SummonedCreatureJustDied(Creature* summoned) override
    {
        if (m_fleshTentacles.erase(summoned->GetObjectGuid()) && m_fleshTentacles.empty())
            HandleWeaken();
    }

    void DoSpawnTentacles()
    {
        // Tentacles Party... Pleasure !
        DoCastSpellIfCan(nullptr, SPELL_SUMMON_EYE_TENTACLES_P2, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT );
        DoCastSpellIfCan(nullptr, SPELL_SUMMON_MOUTH_TENTACLES_1, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT );
        ResetCombatAction(CTHUN_CLAWTENTACLEDELAY, 10000);
        ResetCombatAction(CTHUN_EYETENTACLEDELAY, 40000);

        // Flesh Tentacles inside stomach, two of them
        for (auto const& position : fleshTentaclePositions)
            if (!m_creature->SummonCreature(NPC_FLESH_TENTACLE, position[0], position[1], position[2], position[3], TEMPSPAWN_DEAD_DESPAWN, 0))
            {
                m_instance->SetData(TYPE_CTHUN, FAIL);
                return;
            }
    }

    void StopSpawningTentacles()
    {
        DisableCombatAction(CTHUN_CLAWTENTACLEDELAY);
        DisableCombatAction(CTHUN_EYETENTACLEDELAY);
        m_creature->RemoveAurasDueToSpell(SPELL_GIANT_EYE_TENTACLES_1);
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_EYE_TENTACLES_P2);
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_GIANT_HOOKS_1);
        m_creature->RemoveAurasDueToSpell(SPELL_SUMMON_MOUTH_TENTACLES_1);
    }

    void HandleEmerge()
    {
        if (!m_instance || m_instance->GetData(TYPE_CTHUN) != IN_PROGRESS || m_instance->GetCthunPhase() != CthunPhase::Transition)
            return;

        // Transform and start C'Thun phase
        if (DoCastSpellIfCan(nullptr, SPELL_TRANSFORM) == CAST_OK)
        {
            m_instance->SetCthunPhase(CthunPhase::Body);
            // Make ready for fight
            SetReactState(REACT_AGGRESSIVE);
            DoCastSpellIfCan(nullptr, SPELL_CARAPACE_CTHUN, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
            m_creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE);
            m_creature->SetInCombatWithZone();
        }
        else
            ResetTimer(CTHUN_EMERGE, 250);
    }

    void HandleWeaken()
    {
        if (!m_instance || m_instance->GetData(TYPE_CTHUN) != IN_PROGRESS || m_instance->GetCthunPhase() != CthunPhase::Body)
            return;

        if (DoCastSpellIfCan(nullptr, SPELL_CTHUN_VULNERABLE, CAST_INTERRUPT_PREVIOUS) == CAST_OK)
        {
            m_instance->SetCthunPhase(CthunPhase::Weakened);
            m_creature->RemoveAurasDueToSpell(SPELL_CARAPACE_CTHUN);
            DoBroadcastText(EMOTE_WEAKENED, m_creature);
            StopSpawningTentacles();
            m_instance->CancelCthunSwallows();
            ResetTimer(CTHUN_WEAKENED_END, 45 * IN_MILLISECONDS);
        }
        else
            ResetTimer(CTHUN_WEAKEN, 250);
    }

    void HandleEndWeaken()
    {
        if (m_instance->GetData(TYPE_CTHUN) != IN_PROGRESS || m_instance->GetCthunPhase() != CthunPhase::Weakened)
            return;

        // Handle carapace and tentacles respawn when the vulnerability spell expires
        if (!m_creature->HasAura(SPELL_CARAPACE_CTHUN) &&
            DoCastSpellIfCan(nullptr, SPELL_CARAPACE_CTHUN, CAST_TRIGGERED) != CAST_OK)
        {
            ResetTimer(CTHUN_WEAKENED_END, 250);
            return;
        }
        m_instance->SetCthunPhase(CthunPhase::Body);
        DoSpawnTentacles();
    }

    void ExecuteAction(uint32 action) override
    {
        if (!m_instance || m_instance->GetCthunPhase() != CthunPhase::Body)
            return;

        switch (action)
        {
            case CTHUN_CLAWTENTACLEDELAY:
                // The first Giant Claw Tentacle (at phase 2 start of after weakened state) is a single isolated cast,
                // all after are on periodic timer through dedicated spell
                // Check for valid player
                if (Player* player = m_instance->SelectCthunSurfacePlayer(*m_creature))
                {
                    player->CastSpell(nullptr, SPELL_SUMMON_GIANT_HOOK_TENTACLE, TRIGGERED_OLD_TRIGGERED);
                    // All further summons are handled in periodic spell SPELL_SUMMON_GIANT_HOOKS_1
                    if (DoCastSpellIfCan(nullptr, SPELL_SUMMON_GIANT_HOOKS_1, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT ) == CAST_OK)
                        DisableCombatAction(action);
                    // In case of failure, try another single cast
                    else
                        ResetCombatAction(action, 30000);
                }
                break;
            case CTHUN_EYETENTACLEDELAY:
                // The first Giant Eye Tentacle (at phase 2 start of after weakened state, 30 after first Giant Claw Tentacle) is a single isolated cast,
                // all after are on periodic timer through dedicated spell
                // Check for valid player
                if (Player* player = m_instance->SelectCthunSurfacePlayer(*m_creature))
                {
                    player->CastSpell(nullptr, SPELL_SUMMON_GIANT_EYE_TENTACLE, TRIGGERED_OLD_TRIGGERED);
                    // All further summons are handled in periodic spell SPELL_GIANT_EYE_TENTACLES_1
                    if (DoCastSpellIfCan(nullptr, SPELL_GIANT_EYE_TENTACLES_1, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT ) == CAST_OK)
                        DisableCombatAction(action);
                    // In case of failure, try another single cast
                    else
                        ResetCombatAction(action, 30000);
                }
                break;
            default:
                break;
        }
    }
};

/*######
## npc_giant_claw_tentacle
######*/

enum
{
    SPELL_GIANT_GROUND_RUPTURE        = 26478,
    SPELL_HAMSTRING                   = 26211,
    SPELL_THRASH                      = 3391,
    SPELL_SUBMERGE_VISUAL             = 28819,
    SPELL_TELEPORT_GIANT_HOOK         = 26191,
    SPELL_TELEPORT_GIANT_HOOK_TRIGGER = 26205,
    SPELL_GROUND_TREMOR               = 6524,
    SPELL_DESPAWN_TENT_PORT           = 26404,

    SPELL_GROUND_RUPTURE            = 26139,
};

enum GiantClawActions
{
    GIANTCLAW_ACTION_MAX,
    GIANTCLAW_CHECKTARGET = GIANTCLAW_ACTION_MAX,
    GIANTCLAW_RUPTURE,
    GIANTCLAW_GROUND_TREMOR,
};

struct npc_giant_claw_tentacleAI : public CombatAI
{
    npc_giant_claw_tentacleAI(Creature* creature) : CombatAI(creature, GIANTCLAW_ACTION_MAX), m_instance(GetCthunInstance(creature))
    {
        AddCustomAction(GIANTCLAW_CHECKTARGET, 5000u, [&]() { CheckMeleeTarget(); });
        AddCustomAction(GIANTCLAW_RUPTURE, 2000u, [&]() { HandleRupture(); });
        AddCustomAction(GIANTCLAW_GROUND_TREMOR, 7000u, [&]() { HandleGroundTremor(); });
    }

    instance_temple_of_ahnqiraj* m_instance;
    ObjectGuid m_portalGuid;
    ObjectGuid m_relocationTarget;
    uint8 m_secondsWithoutMelee = 0;

    void Reset() override
    {
        CombatAI::Reset();
        m_secondsWithoutMelee = 0;
        m_creature->SetImmobilizedState(true);
    }

    void JustSummoned(Creature* summon) override
    {
        if (summon->GetEntry() == NPC_GIANT_TENTACLE_PORTAL)
            m_portalGuid = summon->GetObjectGuid();
        else if (summon->GetEntry() == NPC_GIANT_CLAW_TENTACLE)
        {
            if (Player* target = m_creature->GetMap()->GetPlayer(m_relocationTarget); target && m_instance->IsCthunSurfacePlayer(*target))
                summon->AI()->AttackStart(target);
            DisableTimer(GIANTCLAW_CHECKTARGET);
            SetCombatScriptStatus(true);
            SetMeleeEnabled(false);
            m_creature->SetTarget(nullptr);
            m_creature->CastSpell(nullptr, SPELL_SUBMERGE_VISUAL, TRIGGERED_OLD_TRIGGERED);
            m_creature->ForcedDespawn(1500);
            if (Creature* portal = m_creature->GetMap()->GetCreature(m_portalGuid))
                portal->ForcedDespawn(1500);
        }
    }

    void HandleRupture()
    {
        DoCastSpellIfCan(nullptr, SPELL_GIANT_GROUND_RUPTURE);
    }

    void HandleGroundTremor()
    {
        DoCastSpellIfCan(nullptr, SPELL_GROUND_TREMOR);
    }

    void JustDied(Unit* /*killer*/) override
    {
        m_creature->CastSpell(nullptr, SPELL_DESPAWN_TENT_PORT, TRIGGERED_OLD_TRIGGERED);
    }

    void CheckMeleeTarget()
    {
        if (!m_instance || m_instance->GetData(TYPE_CTHUN) != IN_PROGRESS)
            return;

        ResetTimer(GIANTCLAW_CHECKTARGET, 1000);
        if (m_creature->SelectAttackingTarget(ATTACKING_TARGET_TOPAGGRO, 0, uint32(0), SELECT_FLAG_IN_MELEE_RANGE))
            m_secondsWithoutMelee = 0;
        else if (m_secondsWithoutMelee < 5)
            ++m_secondsWithoutMelee;
        else if (Player* player = m_instance->SelectCthunSurfacePlayer(*m_creature, false))
        {
            m_relocationTarget = player->GetObjectGuid();
            m_creature->CastSpell(player, SPELL_TELEPORT_GIANT_HOOK_TRIGGER, TRIGGERED_OLD_TRIGGERED);
        }
    }
};

/*######
## at_stomach_cthun
######*/

bool AreaTrigger_at_stomach_cthun(Player* player, AreaTriggerEntry const* at)
{
    instance_temple_of_ahnqiraj* instance = GetCthunInstance(player);
    if (!instance || !player->IsAlive() || player->IsGameMaster() || !instance->IsCthunStomachPlayer(*player))
        return false;

    // The platform launches the player through the trigger at the ceiling.
    if (at->id == AREATRIGGER_STOMACH_1)
    {
        if (Creature* trigger = GetClosestCreatureWithEntry(player, NPC_WORLD_TRIGGER, 20.0f))
            trigger->CastSpell(nullptr, SPELL_EXIT_STOMACH, TRIGGERED_OLD_TRIGGERED);
        else
            player->CastSpell(nullptr, SPELL_EXIT_STOMACH, TRIGGERED_OLD_TRIGGERED);
        return true;
    }

    // Area trigger at the ceiling of C'Thun's stomach (exit or entrance, depending on which way the "food" is going)
    if (at->id == AREATRIGGER_STOMACH_2)
    {
        instance->ReleaseCthunStomachPlayer(*player, true);
        return true;
    }
    return false;
}

// 26152, 26769 - Summon Eye Tentacles
struct PeriodicSummonEyeTrigger : public AuraScript
{
    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        if (Unit* caster = aura->GetCaster())
        {
            auto* instance = GetCthunInstance(caster);
            CthunPhase const phase = aura->GetId() == SPELL_SUMMON_EYE_TENTACLES ? CthunPhase::Eye : CthunPhase::Body;
            if (!instance || instance->GetData(TYPE_CTHUN) != IN_PROGRESS || instance->GetCthunPhase() != phase)
                return;

            uint32 eyeTentaclesSpells[] = { SPELL_SUMMON_EYE_TENTACLE_1, SPELL_SUMMON_EYE_TENTACLE_2, SPELL_SUMMON_EYE_TENTACLE_3, SPELL_SUMMON_EYE_TENTACLE_4, SPELL_SUMMON_EYE_TENTACLE_5, SPELL_SUMMON_EYE_TENTACLE_6, SPELL_SUMMON_EYE_TENTACLE_7, SPELL_SUMMON_EYE_TENTACLE_8 };
            for (auto spellId:eyeTentaclesSpells)
                caster->CastSpell(nullptr, spellId, TRIGGERED_OLD_TRIGGERED);
        }
    }
};

// 26217, 26237, 26398, 26767 - Summon Giant Hook Tentacles, Summon Mouth Tentacles, Summon Hook Tentacles, Summon Giant Eye Tentacles
struct SummonCThunTentacles : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex /*effIdx*/) const override
    {
        auto* instance = GetCthunInstance(spell->GetCaster());
        CthunPhase const phase = spell->m_spellInfo->Id == SPELL_SUMMON_HOOK_TENTACLES_2 ? CthunPhase::Eye : CthunPhase::Body;
        return instance && instance->GetData(TYPE_CTHUN) == IN_PROGRESS && instance->GetCthunPhase() == phase &&
            target->IsPlayer() && instance->IsCthunSurfacePlayer(*static_cast<Player*>(target));
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (Unit* target = spell->GetUnitTarget())
            {
                uint32 spellId;
                switch (spell->m_spellInfo->Id)
                {
                    case SPELL_SUMMON_MOUTH_TENTACLES_2:    spellId = SPELL_SUMMON_MOUTH_TENTACLE;      break;
                    case SPELL_GIANT_EYE_TENTACLES_2:       spellId = SPELL_SUMMON_GIANT_EYE_TENTACLE;  break;
                    case SPELL_SUMMON_HOOK_TENTACLES_2:     spellId = SPELL_SUMMON_HOOK_TENTACLE;       break;
                    case SPELL_SUMMON_GIANT_HOOKS_2:        spellId = SPELL_SUMMON_GIANT_HOOK_TENTACLE; break;
                    default: return;
                }
                target->CastSpell(nullptr, spellId, TRIGGERED_OLD_TRIGGERED);
            }
        }
    }
};

// The beams (including bounces) and Mind Flay only target surface players.
struct CThunSurfaceTargets : public SpellScript
{
    bool OnCheckTarget(Spell const* spell, Unit* target, SpellEffectIndex /*effIdx*/) const override
    {
        auto* instance = GetCthunInstance(spell->GetCaster());
        Player* player = target->GetBeneficiaryPlayer();
        return !instance || (instance->GetData(TYPE_CTHUN) == IN_PROGRESS && player && instance->IsCthunSurfacePlayer(*player));
    }
};

// 26137 - Rotate Trigger
struct RotateTrigger : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (Unit* target = spell->GetUnitTarget())
                target->CastSpell(nullptr, urand(0, 1) ? SPELL_ROTATE_360_LEFT : SPELL_ROTATE_360_RIGHT, TRIGGERED_OLD_TRIGGERED);
        }
    }
};

// 26009, 26136 - Rotate 360
struct PeriodicRotate : public AuraScript
{
    void OnPeriodicTrigger(Aura* aura, PeriodicTriggerData& data) const override
    {
        if (Unit* target = aura->GetTarget())
        {
            // Clear target before changing orientation
            target->SetTarget(nullptr);

            float newAngle = target->GetOrientation();
            if (aura->GetId() == SPELL_ROTATE_360_RIGHT)
                newAngle -= M_PI_F / 35;
            else
                newAngle += M_PI_F / 35;
            newAngle = MapManager::NormalizeOrientation(newAngle);
            target->SetFacingTo(newAngle);
            target->SetOrientation(newAngle);

            data.spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(SPELL_DARK_GLARE);
            data.caster = aura->GetCaster();
            data.target = nullptr;
        }
    }
};

// 26205 - Teleport Giant Hook Tentacle Trigger
struct HookTentacleTrigger : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* caster = spell->GetCaster();
        Unit* target = spell->GetUnitTarget();
        if (effIdx != EFFECT_INDEX_0 || !caster || !caster->IsCreature() || caster->GetEntry() != NPC_GIANT_CLAW_TENTACLE ||
            !target || !target->IsPlayer())
            return;

        if (auto* instance = GetCthunInstance(caster); instance && instance->GetData(TYPE_CTHUN) == IN_PROGRESS &&
            instance->IsCthunSurfacePlayer(*static_cast<Player*>(target)))
            caster->CastSpell(target, SPELL_TELEPORT_GIANT_HOOK, TRIGGERED_OLD_TRIGGERED);
    }
};

// 26332 - Summon Mouth Tentacle
struct CThunMouthTentacle : public AuraScript
{
    void OnApply(Aura* aura, bool apply) const override
    {
        if (apply || aura->GetEffIndex() != EFFECT_INDEX_0 || aura->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        Unit* target = aura->GetTarget();
        if (auto* instance = GetCthunInstance(target); instance && target->IsPlayer())
            instance->SwallowCthunPlayer(*static_cast<Player*>(target));
    }
};

// 26476 - Digestive Acid
struct DigestiveAcidPeriodic : public AuraScript
{
    void OnPeriodicCalculateAmount(Aura* aura, uint32& /*amount*/) const override
    {
        Unit* target = aura->GetTarget();
        if (auto* instance = GetCthunInstance(target); aura->GetEffIndex() == EFFECT_INDEX_0 && instance &&
            instance->GetData(TYPE_CTHUN) == IN_PROGRESS && target->IsPlayer() &&
            instance->IsCthunStomachPlayer(*static_cast<Player*>(target)))
            if (Unit* caster = aura->GetCaster())
                caster->CastSpell(target, SPELL_DIGESTIVE_ACID, TRIGGERED_OLD_TRIGGERED | TRIGGERED_IGNORE_HIT_CALCULATION);
    }
};

// 26399 - Despawn Tentacles
struct DespawnTentacles : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* target = spell->GetUnitTarget();
        if (target->IsCreature())
            static_cast<Creature*>(target)->ForcedDespawn();
    }
};

// 26404 - Despawn Tent Port
struct DespawnTentPort : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        if (Unit* target = spell->GetUnitTarget())
            if (target->IsCreature())
                static_cast<Creature*>(target)->ForcedDespawn();
    }
};

// 26586 - Birth
struct BirthTentacles : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* caster = spell->GetCaster();
        if (!caster->IsCreature())
            return;
        switch (caster->GetEntry())
        {
            case NPC_EYE_TENTACLE:
            case NPC_CLAW_TENTACLE:
                caster->CastSpell(nullptr, SPELL_SUMMON_PORTAL, TRIGGERED_IGNORE_CURRENT_CASTED_SPELL);
                caster->CastSpell(nullptr, SPELL_GROUND_RUPTURE, TRIGGERED_IGNORE_CURRENT_CASTED_SPELL);
                break;
            case NPC_GIANT_CLAW_TENTACLE:
            case NPC_GIANT_EYE_TENTACLE:
                caster->CastSpell(nullptr, SPELL_SUMMON_GIANT_PORTAL, TRIGGERED_IGNORE_CURRENT_CASTED_SPELL);
                break;
        }
    }
};

void AddSC_boss_cthun()
{
    Script* pNewScript = new Script;
    pNewScript->Name = "boss_eye_of_cthun";
    pNewScript->GetAI = &GetNewAIInstance<boss_eye_of_cthunAI>;
    pNewScript->RegisterSelf();

    pNewScript = new Script;
    pNewScript->Name = "boss_cthun";
    pNewScript->GetAI = &GetNewAIInstance<boss_cthunAI>;
    pNewScript->RegisterSelf();

    pNewScript = new Script;
    pNewScript->Name = "mob_giant_claw_tentacle";
    pNewScript->GetAI = &GetNewAIInstance<npc_giant_claw_tentacleAI>;
    pNewScript->RegisterSelf();

    pNewScript = new Script;
    pNewScript->Name = "at_stomach_cthun";
    pNewScript->pAreaTrigger = &AreaTrigger_at_stomach_cthun;
    pNewScript->RegisterSelf();

    RegisterSpellScript<RotateTrigger>("spell_cthun_rotate_trigger");
    RegisterSpellScript<SummonCThunTentacles>("spell_cthun_tentacles_summon");
    RegisterSpellScript<HookTentacleTrigger>("spell_hook_tentacle_trigger");
    RegisterSpellScript<CThunSurfaceTargets>("spell_cthun_surface_targets");
    RegisterSpellScript<PeriodicSummonEyeTrigger>("spell_cthun_periodic_eye_trigger");
    RegisterSpellScript<PeriodicRotate>("spell_cthun_periodic_rotate");
    RegisterSpellScript<CThunMouthTentacle>("spell_cthun_mouth_tentacle");
    RegisterSpellScript<DigestiveAcidPeriodic>("spell_cthun_digestive_acid_periodic");
    RegisterSpellScript<DespawnTentacles>("spell_despawn_tentacles");
    RegisterSpellScript<DespawnTentPort>("spell_despawn_tent_port");
    RegisterSpellScript<BirthTentacles>("spell_birth_tentacles");
}
