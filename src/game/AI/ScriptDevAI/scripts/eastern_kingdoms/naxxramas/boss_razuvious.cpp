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
SDName: Boss_Razuvious
SDCategory: Naxxramas
EndScriptData */

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "naxxramas.h"

enum
{
    SAY_AGGRO1               = 13075,
    SAY_AGGRO2               = 13076,
    SAY_AGGRO3               = 13078,
    SAY_AGGRO4               = 13080,
    SAY_SLAY                 = 13081,
    SAY_UNDERSTUDY_TAUNT_1   = 13077,
    SAY_UNDERSTUDY_TAUNT_2   = 13072,
    SAY_UNDERSTUDY_TAUNT_3   = 13073,
    SAY_UNDERSTUDY_TAUNT_4   = 13074,
    SAY_DEATH                = 13079,

    SPELL_MIND_EXHAUSTION    = 29051,
    SPELL_TAUNT              = 29060,
    SPELL_SHIELD_WALL        = 29061,
    SPELL_HOPELESS           = 29125,
};

static const float resetZ = 285.0f;         // Above this altitude, Razuvious is outside his combat area (in the stairs) and should reset (leashing)

enum RazuviousActions
{
    RAZUVIOUS_ACTION_MAX,
};

struct boss_razuviousAI : public BossAI
{
    boss_razuviousAI(Creature* creature) : BossAI(creature, RAZUVIOUS_ACTION_MAX),
        m_instance(static_cast<instance_naxxramas*>(creature->GetInstanceData()))
    {
        m_creature->GetCombatManager().SetLeashingCheck([&](Unit*, float, float, float z) { return z > resetZ; });
        SetDataType(TYPE_RAZUVIOUS);
        AddOnAggroText(SAY_AGGRO1, SAY_AGGRO2, SAY_AGGRO3, SAY_AGGRO4);
        AddOnKillText(SAY_SLAY);
        AddOnDeathText(SAY_DEATH);
    }

    void Aggro(Unit* who) override
    {
        // The arena and the far end of the stables occupy different map grids.
        // Load the latter before the boss's creature links process the pull.
        m_creature->GetMap()->LoadGrid(2870.f, -3275.f);
        BossAI::Aggro(who);
    }

    void SpellHit(Unit* /*caster*/, const SpellEntry* spellInfo) override
    {
        // Every time a Deathknight Understudy taunts Razuvious, he will yell its disappointment
        if (spellInfo->Id == SPELL_TAUNT)
        {
            switch (urand(0, 3))
            {
                case 0: DoBroadcastText(SAY_UNDERSTUDY_TAUNT_1, m_creature); break;
                case 1: DoBroadcastText(SAY_UNDERSTUDY_TAUNT_2, m_creature); break;
                case 2: DoBroadcastText(SAY_UNDERSTUDY_TAUNT_3, m_creature); break;
                case 3: DoBroadcastText(SAY_UNDERSTUDY_TAUNT_4, m_creature); break;
            }
        }
    }

    void EnterEvadeMode() override
    {
        if (IsReturningHome())
            return;

        if (m_instance)
        {
            for (ObjectGuid guid : m_instance->GetRazuviousUnderstudies())
            {
                if (Creature* understudy = m_creature->GetMap()->GetCreature(guid))
                {
                    understudy->BreakCharmIncoming();
                    understudy->RemoveAurasDueToSpell(SPELL_MIND_EXHAUSTION);
                    understudy->RemoveAurasDueToSpell(SPELL_SHIELD_WALL);
                    understudy->RemoveSpellCooldown(SPELL_TAUNT);
                    understudy->RemoveSpellCooldown(SPELL_SHIELD_WALL);
                }
            }
        }

        BossAI::EnterEvadeMode();
    }

    void JustDied(Unit* killer) override
    {
        BossAI::JustDied(killer);

        if (m_instance)
            for (ObjectGuid guid : m_instance->GetRazuviousUnderstudies())
                if (Creature* understudy = m_creature->GetMap()->GetCreature(guid); understudy && understudy->IsAlive())
                    understudy->CastSpell(understudy, SPELL_HOPELESS, TRIGGERED_OLD_TRIGGERED);
    }

private:
    instance_naxxramas* m_instance;
};

struct RazuviousMindControl : public AuraScript
{
    void OnAfterApply(Aura* aura, bool apply) const override
    {
        // After application the charm handler has installed the player as the charmer.
        if (apply && aura->GetEffIndex() == EFFECT_INDEX_0 && aura->GetTarget()->GetEntry() == NPC_DEATHKNIGHT_UNDERSTUDY &&
            aura->GetCasterGuid().IsPlayer() && aura->GetTarget()->HasCharmer(aura->GetCasterGuid()))
            aura->SetScriptValue(1);
    }

    void OnApply(Aura* aura, bool apply) const override
    {
        if (apply || !aura->GetScriptValue() || aura->GetRemoveMode() == AURA_REMOVE_BY_DELETE)
            return;

        Unit* target = aura->GetTarget();
        if (target->IsAlive() && !target->HasCharmer())
            target->CastSpell(target, SPELL_MIND_EXHAUSTION, TRIGGERED_OLD_TRIGGERED);
    }
};

void AddSC_boss_razuvious()
{
    Script* newScript = new Script;
    newScript->Name = "boss_razuvious";
    newScript->GetAI = &GetNewAIInstance<boss_razuviousAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<RazuviousMindControl>("spell_razuvious_mind_control");
}
