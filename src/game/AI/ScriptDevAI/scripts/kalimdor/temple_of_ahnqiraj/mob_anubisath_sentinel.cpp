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
SDName: mob_anubisath_sentinel
SD%Complete: 100
SDComment: mob_anubisath_sentinel, mob_anubisath_defender
SDCategory: Temple of Ahn'Qiraj
EndScriptData

*/

#include "AI/ScriptDevAI/base/CombatAI.h"
#include "AI/ScriptDevAI/include/sc_common.h"
#include "Maps/SpawnGroupDefines.h"

/*######
## npc_anubisath_sentinel
######*/

enum
{
    EMOTE_GENERIC_FRENZY            = -1000002,
    EMOTE_SHARE_POWERS              = -1531047,

    SPELL_PERIODIC_MANA_BURN        = 812,
    SPELL_MENDING                   = 2147,
    SPELL_PERIODIC_SHADOW_STORM     = 2148,
    SPELL_PERIODIC_THUNDERCLAP      = 2834,
    SPELL_MORTAL_STRIKE             = 9347,
    SPELL_FIRE_ARCANE_REFLECT       = 13022,
    SPELL_SHADOW_FROST_REFLECT      = 19595,
    SPELL_PERIODIC_KNOCK_AWAY       = 21737,
    SPELL_THORNS                    = 25777,
    SPELL_TRANSFER_POWER            = 2400,
    SPELL_HEAL_BRETHEN              = 26565,

    SPELL_ENRAGE                    = 8599,
};

enum AnubSentinelActions
{
    ANUBSENTINEL_BERSERK_HP_CHECK,
    ANUBSENTINEL_ACTION_MAX,
};

struct npc_anubisath_sentinelAI : public CombatAI
{
    npc_anubisath_sentinelAI(Creature* creature) : CombatAI(creature, ANUBSENTINEL_ACTION_MAX)
    {
        AddTimerlessCombatAction(ANUBSENTINEL_BERSERK_HP_CHECK, true);         // Soft enrage at 30% HP
    }

    int32 m_myAbility = 0;

    void Reset() override
    {
        CombatAI::Reset();
        m_myAbility = 0;
    }

    void GetAIInformation(ChatHandler& reader) override
    {
        SpawnGroupEntry const* group = GetPack();
        reader.PSendSysMessage("Anubisath Sentinel - group %u, own ability %u", group ? group->Id : 0, uint32(m_myAbility));
    }

    SpawnGroupEntry const* GetPack() const
    {
        return m_creature->GetMap()->GetMapDataContainer().GetSpawnGroupByGuid(m_creature->GetDbGuid(), TYPEID_UNIT);
    }

    void Aggro(Unit* /*who*/) override
    {
        if (m_myAbility)
            return;

        int32 abilities[] = { SPELL_PERIODIC_MANA_BURN, SPELL_MENDING, SPELL_PERIODIC_SHADOW_STORM, SPELL_PERIODIC_THUNDERCLAP,
            SPELL_MORTAL_STRIKE, SPELL_FIRE_ARCANE_REFLECT, SPELL_SHADOW_FROST_REFLECT, SPELL_PERIODIC_KNOCK_AWAY, SPELL_THORNS };
        std::shuffle(std::begin(abilities), std::end(abilities), *GetRandomGenerator());
        SetAbility(abilities[0]);
        if (SpawnGroupEntry const* group = GetPack())
        {
            size_t nextAbility = 1;
            for (SpawnGroupDbGuids const& member : group->DbGuids)
                if (Creature* buddy = m_creature->GetMap()->GetCreature(member.DbGuid); buddy && buddy != m_creature && buddy->IsAlive())
                    if (auto* buddyAI = dynamic_cast<npc_anubisath_sentinelAI*>(buddy->AI()); buddyAI && nextAbility < std::size(abilities))
                        buddyAI->SetAbility(abilities[nextAbility++]);
        }
    }

    void SetAbility(int32 ability)
    {
        if (m_myAbility)
            return;

        m_myAbility = ability;
        DoCastSpellIfCan(m_creature, m_myAbility, CAST_TRIGGERED);
    }

    void JustDied(Unit* /*killer*/) override
    {
        SpawnGroupEntry const* group = GetPack();
        if (!group || !m_myAbility)
            return;

        bool announced = false;
        for (SpawnGroupDbGuids const& member : group->DbGuids)
        {
            if (Creature* buddy = m_creature->GetMap()->GetCreature(member.DbGuid); buddy && buddy != m_creature && buddy->IsAlive())
            {
                if (!announced)
                {
                    DoScriptText(EMOTE_SHARE_POWERS, m_creature);
                    announced = true;
                }
                m_creature->CastCustomSpell(buddy, SPELL_TRANSFER_POWER, &m_myAbility, nullptr, nullptr, TRIGGERED_OLD_TRIGGERED, nullptr);
            }
        }
    }

    void ExecuteAction(uint32 action) override
    {
        if (action == ANUBSENTINEL_BERSERK_HP_CHECK)
        {
            if (m_creature->GetHealthPercent() < 30.0f)
            {
                if (DoCastSpellIfCan(m_creature, SPELL_ENRAGE) == CAST_OK)
                {
                    DoScriptText(EMOTE_GENERIC_FRENZY, m_creature);
                    DisableCombatAction(action);
                }
            }
        }
    }
};

struct SharePowers : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (Unit* caster = spell->GetCaster())
            {
                uint32 spellId = spell->m_currentBasePoints[EFFECT_INDEX_0];
                if (Unit* unitTarget = spell->GetUnitTarget())
                {
                    caster->CastSpell(unitTarget, spellId, TRIGGERED_OLD_TRIGGERED);              // Cast own ability on target
                    caster->CastSpell(unitTarget, SPELL_HEAL_BRETHEN, TRIGGERED_OLD_TRIGGERED);   // Heal Brethren
                }
            }
        }
    }
};

/*######
## npc_anubisath_defender
######*/

enum
{
    SPELL_SHADOW_STORM      = 26555,
    SPELL_METEOR            = 26558,
    SPELL_ENRAGE_DEFENDER   = 8269,
    SPELL_EXPLODE           = 25698,
    // SPELL_SHADOW_FROST_REFLECT      = 19595, // Same as Anubisath Sentinel
    // SPELL_FIRE_ARCANE_REFLECT       = 13022, // Same as Anubisath Sentinel
    SPELL_THUNDERCLAP       = 26554,
    SPELL_PLAGUE            = 26556,
    SPELL_SUMMON_WARRIOR    = 17431,
    SPELL_SUMMON_SWARMGUARD = 17430

};

enum AnubDefenderActions
{
    ANUBDEFENDER_HP_CHECK,
    ANUBDEFENDER_METEOR,
    ANUBDEFENDER_PLAGUE,
    ANUBDEFENDER_THUNDERCLAP,
    ANUBDEFENDER_SHADOW_STORM,
    ANUBDEFENDER_SUMMON,
    ANUBDEFENDER_ACTION_MAX,
};

struct npc_anubisath_defenderAI : public CombatAI
{
    npc_anubisath_defenderAI(Creature* creature) : CombatAI(creature, ANUBDEFENDER_ACTION_MAX), m_instance(static_cast<ScriptedInstance*>(creature->GetInstanceData()))
    {
        AddTimerlessCombatAction(ANUBDEFENDER_HP_CHECK, true);         // Enrage or explode at 10% HP
        AddCombatAction(ANUBDEFENDER_METEOR, true);
        AddCombatAction(ANUBDEFENDER_PLAGUE, true);
        AddCombatAction(ANUBDEFENDER_THUNDERCLAP, true);
        AddCombatAction(ANUBDEFENDER_SHADOW_STORM, true);
        AddCombatAction(ANUBDEFENDER_SUMMON, 3 * IN_MILLISECONDS, 5 * IN_MILLISECONDS);
    }

    ScriptedInstance* m_instance;

    void Aggro(Unit* /*who*/) override
    {
        // At each aggro Anubisath Defender randomises its four abilities
        m_creature->RemoveAllAuras();
        // Pick between the two reflect spells
        uint32 reflectSpellId = (urand(0, 1) ? SPELL_FIRE_ARCANE_REFLECT : SPELL_SHADOW_FROST_REFLECT);
        DoCastSpellIfCan(m_creature, reflectSpellId, CAST_TRIGGERED);
        // Pick between Meteor and Plague
        if (urand(0, 1))
            ResetCombatAction(ANUBDEFENDER_METEOR, urand(6, 10) * IN_MILLISECONDS);
        else
            ResetCombatAction(ANUBDEFENDER_PLAGUE, urand(6, 10) * IN_MILLISECONDS);
        // Pick between Shadow Storm and Thunderclap
        if (urand(0, 1))
            ResetCombatAction(ANUBDEFENDER_THUNDERCLAP, urand(5, 8) * IN_MILLISECONDS);
        else
            ResetCombatAction(ANUBDEFENDER_SHADOW_STORM, urand(5, 8) * IN_MILLISECONDS);
        // The ability at 10% is randomised when the event triggers
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case ANUBDEFENDER_HP_CHECK:
            {
                if (m_creature->GetHealthPercent() < 10.0f)
                {
                    if (urand(0, 1))
                    {
                        if (DoCastSpellIfCan(m_creature, SPELL_ENRAGE_DEFENDER) == CAST_OK)
                        {
                            DoScriptText(EMOTE_GENERIC_FRENZY, m_creature);
                            DisableCombatAction(action);
                        }
                    }
                    else
                    {
                        if (DoCastSpellIfCan(m_creature, SPELL_EXPLODE) == CAST_OK)
                            DisableCombatAction(action);
                    }
                }
                break;
            }
            case ANUBDEFENDER_METEOR:
            {
                if (Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, uint32(0), SELECT_FLAG_PLAYER ))
                {
                    if (DoCastSpellIfCan(target, SPELL_METEOR, TRIGGERED_OLD_TRIGGERED) == CAST_OK)
                        ResetCombatAction(action, urand(8, 12) * IN_MILLISECONDS);
                }
                break;
            }
            case ANUBDEFENDER_PLAGUE:
            {
                if (Unit* target = m_creature->SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, uint32(0), SELECT_FLAG_SKIP_TANK))
                {
                    if (DoCastSpellIfCan(target, SPELL_PLAGUE, TRIGGERED_OLD_TRIGGERED) == CAST_OK)
                        ResetCombatAction(action, urand(8, 12) * IN_MILLISECONDS);
                }
                break;
            }
            case ANUBDEFENDER_SHADOW_STORM:
            {
                if (DoCastSpellIfCan(nullptr, SPELL_SHADOW_STORM, TRIGGERED_OLD_TRIGGERED) == CAST_OK)
                    ResetCombatAction(action, urand(6, 10) * IN_MILLISECONDS);
                break;
            }
            case ANUBDEFENDER_THUNDERCLAP:
            {
                if (DoCastSpellIfCan(nullptr, SPELL_THUNDERCLAP, TRIGGERED_OLD_TRIGGERED) == CAST_OK)
                    ResetCombatAction(action, urand(6, 10) * IN_MILLISECONDS);
                break;
            }
            case ANUBDEFENDER_SUMMON:
            {
                if (urand(0, 1))
                {
                    if (DoCastSpellIfCan(nullptr, SPELL_SUMMON_SWARMGUARD, TRIGGERED_OLD_TRIGGERED) == CAST_OK)
                        ResetCombatAction(action, urand(12, 16) * IN_MILLISECONDS);
                }
                else
                {
                    if (DoCastSpellIfCan(nullptr, SPELL_SUMMON_WARRIOR, TRIGGERED_OLD_TRIGGERED) == CAST_OK)
                        ResetCombatAction(action, urand(12, 16) * IN_MILLISECONDS);
                }
                break;
            }
            default:
                break;
        }
    }
};

void AddSC_mob_anubisath_sentinel()
{
    Script* newScript = new Script;
    newScript->Name = "mob_anubisath_sentinel";
    newScript->GetAI = &GetNewAIInstance<npc_anubisath_sentinelAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "mob_anubisath_defender";
    newScript->GetAI = &GetNewAIInstance<npc_anubisath_defenderAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<SharePowers>("spell_anubisath_share_powers");
}
