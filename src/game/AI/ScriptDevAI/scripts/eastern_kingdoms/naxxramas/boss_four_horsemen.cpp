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
SDName: Boss_Four_Horsemen
SD%Complete: 99
SDComment: Percentage of say for special text is guessed based on videos
SDCategory: Naxxramas
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "naxxramas.h"

enum
{
    // ***** Yells *****
    // lady blaumeux
    SAY_BLAU_AGGRO          = 13010,
    SAY_BLAU_SPECIAL        = 13013,
    SAY_BLAU_SLAY           = 13012,
    SAY_BLAU_DEATH          = 13011,

    // alexandros mograine
    SAY_MORG_AGGRO1         = 13051,
    SAY_MORG_AGGRO2         = 13052,
    SAY_MORG_AGGRO3         = 13053,
    SAY_MORG_SLAY1          = 13055,
    SAY_MORG_SLAY2          = 13056,
    SAY_MORG_SPECIAL        = 13057,
    SAY_MORG_DEATH          = 13054,

    // thane korthazz
    SAY_KORT_AGGRO          = 13034,
    SAY_KORT_SPECIAL        = 13037,
    SAY_KORT_SLAY           = 13036,
    SAY_KORT_DEATH          = 13035,

    // sir zeliek
    SAY_ZELI_AGGRO          = 13097,
    SAY_ZELI_SPECIAL        = 13100,
    SAY_ZELI_SLAY           = 13099,
    SAY_ZELI_DEATH          = 13098,

    SPELL_SHIELD_WALL       = 29061,
    SPELL_RIGHTEOUS_FIRE    = 28881,
    SPELL_MARK_DAMAGE       = 28836,
    SPELL_MARK_OF_BLAUMEUX  = 28833,
    SPELL_MARK_OF_MOGRAINE  = 28834,
    SPELL_MARK_OF_KORTHAZZ  = 28832,
    SPELL_MARK_OF_ZELIEK    = 28835,

    MARK_CASTS_TO_ENRAGE    = 100,
};

// The knights can pursue targets through the doorway before reaching the hallway leash.
static const Position hallwayLeashStart = {2600.15f, -3008.61f, 0.0f, 0.0f};
static const Position hallwayLeashEnd = {2579.34f, -3029.44f, 0.0f, 0.0f};

enum HorsemanActions
{
    HORSEMAN_SHIELD_WALL,
    HORSEMAN_SPECIAL_TEXT,
    HORSEMAN_ACTIONS_MAX,
};

struct boss_horsemanAI : public BossAI
{
    boss_horsemanAI(Creature* creature, uint32 markSpell, int32 specialText)
        : BossAI(creature, HORSEMAN_ACTIONS_MAX), m_markSpell(markSpell), m_specialText(specialText)
    {
        AddTimerlessCombatAction(HORSEMAN_SHIELD_WALL, true);
        AddCombatAction(HORSEMAN_SPECIAL_TEXT, 5s, 120s);
        m_creature->GetCombatManager().SetLeashingCheck([](Unit*, float x, float y, float)
        {
            return (hallwayLeashEnd.x - hallwayLeashStart.x) * (y - hallwayLeashStart.y) >
                   (hallwayLeashEnd.y - hallwayLeashStart.y) * (x - hallwayLeashStart.x);
        });
    }

    void Reset() override
    {
        BossAI::Reset();
        m_firstShieldWallCast = false;
        m_marksCast = 0;
        m_creature->RemoveSpellCooldown(SPELL_SHIELD_WALL);
    }

    void Aggro(Unit* who) override
    {
        BossAI::Aggro(who);
        if (InstanceData* instance = m_creature->GetInstanceData())
            instance->SetData(TYPE_FOUR_HORSEMEN, IN_PROGRESS);

        if (m_creature->GetEntry() == NPC_MOGRAINE)
            DoCastSpellIfCan(m_creature, SPELL_RIGHTEOUS_FIRE, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void EnterEvadeMode() override
    {
        // The instance handles group reset after this knight has left combat.
        CombatAI::EnterEvadeMode();
    }

    void OnSpellCast(SpellEntry const* spellInfo, Unit* /*target*/) override
    {
        if (spellInfo->Id != m_markSpell || m_marksCast >= MARK_CASTS_TO_ENRAGE)
            return;

        if (++m_marksCast == MARK_CASTS_TO_ENRAGE)
        {
            m_creature->RemoveSpellCooldown(m_markSpell);
            m_creature->SetSpellList(m_creature->GetCreatureInfo()->SpellList + 1);
        }
    }

    void ExecuteAction(uint32 action) override
    {
        if (action == HORSEMAN_SPECIAL_TEXT)
        {
            DoBroadcastText(m_specialText, m_creature);
            ResetCombatAction(action, RandomTimer(5s, 120s));
            return;
        }

        float const health = m_creature->GetHealthPercent();
        if (!m_firstShieldWallCast)
        {
            if (health > 50.0f || DoCastSpellIfCan(nullptr, SPELL_SHIELD_WALL) != CAST_OK)
                return;

            m_firstShieldWallCast = true;
        }

        // Crossing 20% during the first Shield Wall's cooldown consumes the second trigger.
        if (health <= 20.0f && (!m_creature->IsSpellReady(SPELL_SHIELD_WALL) ||
                              DoCastSpellIfCan(nullptr, SPELL_SHIELD_WALL) == CAST_OK))
            DisableCombatAction(HORSEMAN_SHIELD_WALL);
    }

private:
    uint32 const m_markSpell;
    int32 const m_specialText;
    uint32 m_marksCast = 0;
    bool m_firstShieldWallCast = false;
};

struct boss_lady_blaumeuxAI : public boss_horsemanAI
{
    boss_lady_blaumeuxAI(Creature* creature) : boss_horsemanAI(creature, SPELL_MARK_OF_BLAUMEUX, SAY_BLAU_SPECIAL)
    {
        AddOnAggroText(SAY_BLAU_AGGRO);
        AddOnKillText(SAY_BLAU_SLAY);
        AddOnDeathText(SAY_BLAU_DEATH);
    }
};

struct boss_alexandros_mograineAI : public boss_horsemanAI
{
    boss_alexandros_mograineAI(Creature* creature) : boss_horsemanAI(creature, SPELL_MARK_OF_MOGRAINE, SAY_MORG_SPECIAL)
    {
        AddOnAggroText(SAY_MORG_AGGRO1, SAY_MORG_AGGRO2, SAY_MORG_AGGRO3);
        AddOnKillText(SAY_MORG_SLAY1, SAY_MORG_SLAY2);
        AddOnDeathText(SAY_MORG_DEATH);
    }
};

struct boss_thane_korthazzAI : public boss_horsemanAI
{
    boss_thane_korthazzAI(Creature* creature) : boss_horsemanAI(creature, SPELL_MARK_OF_KORTHAZZ, SAY_KORT_SPECIAL)
    {
        AddOnAggroText(SAY_KORT_AGGRO);
        AddOnKillText(SAY_KORT_SLAY);
        AddOnDeathText(SAY_KORT_DEATH);
    }
};

struct boss_sir_zeliekAI : public boss_horsemanAI
{
    boss_sir_zeliekAI(Creature* creature) : boss_horsemanAI(creature, SPELL_MARK_OF_ZELIEK, SAY_ZELI_SPECIAL)
    {
        AddOnAggroText(SAY_ZELI_AGGRO);
        AddOnKillText(SAY_ZELI_SLAY);
        AddOnDeathText(SAY_ZELI_DEATH);
    }
};

// 28832 - Mark of Korth'azz
// 28833 - Mark of Blaumeux
// 28834 - Mark of Mograine
// 28835 - Mark of Zeliek
struct HorsemenMark : public AuraScript
{
    void OnApply(Aura* aura, bool apply) const override
    {
        if (!apply)
            return;

        Unit* caster = aura->GetCaster();
        if (!caster)
            return;

        Unit* target = aura->GetTarget();
        uint32 const entry = caster->GetEntry();
        if (target->IsPlayer() && entry >= NPC_MOGRAINE && entry <= NPC_BLAUMEUX)
            caster->getThreatManager().modifyThreatPercent(target, -50);

        int32 damage;
        switch (aura->GetStackAmount())
        {
            case 1: return;
            case 2: damage = 250; break;
            case 3: damage = 1000; break;
            case 4: damage = 3000; break;
            default: damage = 1000 * aura->GetStackAmount(); break;
        }

        caster->CastCustomSpell(target, SPELL_MARK_DAMAGE, &damage, nullptr, nullptr, TRIGGERED_OLD_TRIGGERED, nullptr, aura);
    }
};

void AddSC_boss_four_horsemen()
{
    Script* newScript = new Script;
    newScript->Name = "boss_lady_blaumeux";
    newScript->GetAI = &GetNewAIInstance<boss_lady_blaumeuxAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "boss_alexandros_mograine";
    newScript->GetAI = &GetNewAIInstance<boss_alexandros_mograineAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "boss_thane_korthazz";
    newScript->GetAI = &GetNewAIInstance<boss_thane_korthazzAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "boss_sir_zeliek";
    newScript->GetAI = &GetNewAIInstance<boss_sir_zeliekAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<HorsemenMark>("spell_horsemen_mark");
}
