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
SDName: Boss_Patchwerk
SD%Complete: 100
SDComment:
SDCategory: Naxxramas
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "naxxramas.h"
#include <array>

enum
{
    SAY_AGGRO1                  = 13068,
    SAY_AGGRO2                  = 13069,
    SAY_SLAY                    = 13071,
    SAY_DEATH                   = 13070,

    EMOTE_GENERIC_BERSERK       = 4428,
    EMOTE_GENERIC_ENRAGED       = 2384,

    SPELL_HATEFULSTRIKE_PRIMER  = 28307,
    SPELL_HATEFULSTRIKE         = 28308,
    SPELL_ENRAGE                = 28131,
    SPELL_BERSERK               = 26662,
    SPELL_SLIMEBOLT             = 32309,
};

static constexpr std::size_t HatefulStrikeThreatSlots = 4;
static constexpr float HatefulStrikeThreat = 500.0f;
static constexpr auto HatefulStrikeInterval = 1200ms;
static constexpr auto SlimeBoltDelay = 30s;
static constexpr auto SlimeBoltInterval = 5s;

enum PatchwerkActions
{
    PATCHWERK_ENRAGE,
    PATCHWERK_BERSERK,
    PATCHWERK_HATEFUL_STRIKE,
    PATCHWERK_SLIME_BOLT,
    PATCHWERK_ACTIONS_MAX,
};

struct boss_patchwerkAI : public BossAI
{
    boss_patchwerkAI(Creature* creature) : BossAI(creature, PATCHWERK_ACTIONS_MAX)
    {
        SetDataType(TYPE_PATCHWERK);
        AddOnKillText(SAY_SLAY);
        AddOnDeathText(SAY_DEATH);
        AddOnAggroText(SAY_AGGRO1, SAY_AGGRO2);
        AddTimerlessCombatAction(PATCHWERK_ENRAGE, true);
        AddCombatAction(PATCHWERK_BERSERK, 7min);
        AddCombatAction(PATCHWERK_HATEFUL_STRIKE, HatefulStrikeInterval);
        AddCombatAction(PATCHWERK_SLIME_BOLT, true);
    }

    void Reset() override
    {
        BossAI::Reset();
        // These actions own the timers, including on worlds that still have the old spell list.
        m_creature->SetSpellList(0);
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case PATCHWERK_ENRAGE:
                if (m_creature->GetHealthPercent() <= 5.0f && DoCastSpellIfCan(nullptr, SPELL_ENRAGE) == CAST_OK)
                {
                    DoBroadcastText(EMOTE_GENERIC_ENRAGED, m_creature);
                    DisableCombatAction(action);
                }
                break;
            case PATCHWERK_BERSERK:
                if (DoCastSpellIfCan(nullptr, SPELL_BERSERK) == CAST_OK)
                {
                    DoBroadcastText(EMOTE_GENERIC_BERSERK, m_creature);
                    DisableCombatAction(action);
                    ResetCombatAction(PATCHWERK_SLIME_BOLT, SlimeBoltDelay);
                }
                break;
            case PATCHWERK_HATEFUL_STRIKE:
                if (DoCastSpellIfCan(nullptr, SPELL_HATEFULSTRIKE_PRIMER) == CAST_OK)
                    ResetCombatAction(action, HatefulStrikeInterval);
                break;
            case PATCHWERK_SLIME_BOLT:
                if (DoCastSpellIfCan(nullptr, SPELL_SLIMEBOLT) == CAST_OK)
                    ResetCombatAction(action, SlimeBoltInterval);
                break;
        }
    }
};

// 28307 - Hateful Strike Primer
struct HatefulStrikePrimer : public SpellScript
{
    bool OnCheckTarget(Spell const* /*spell*/, Unit* /*target*/, SpellEffectIndex /*effIdx*/) const override
    {
        // Resolve the dummy once per cast from the threat list.
        return false;
    }

    void OnSuccessfulFinish(Spell* spell) const override
    {
        Unit* caster = spell->GetCaster();
        SpellEntry const* strike = sSpellTemplate.LookupEntry<SpellEntry>(SPELL_HATEFULSTRIKE);
        if (!caster || !caster->CanHaveThreatList() || !strike)
            return;

        auto& threat = caster->getThreatManager();
        auto const& references = threat.getThreatList();
        std::vector<HostileReference const*> rankedPlayers;
        rankedPlayers.reserve(references.size());
        for (HostileReference const* ref : references)
            if (Unit* player = ref->getTarget(); player && player->IsPlayer() && player->IsAlive() && caster->IsInMap(player))
                rankedPlayers.push_back(ref);

        // Take the top four players before checking range. A ranged player can occupy a slot.
        std::stable_sort(rankedPlayers.begin(), rankedPlayers.end(),
            [](HostileReference const* left, HostileReference const* right) { return left->getThreat() > right->getThreat(); });

        auto isMeleeCandidate = [caster, strike](Unit* player)
        {
            return player && player->IsPlayer() && player->IsAlive() && caster->IsInMap(player) &&
                caster->CanAttackSpell(player, strike) && caster->CanReachWithMeleeAttack(player) &&
                caster->IsWithinLOSInMap(player, true);
        };

        Unit* target = nullptr;
        std::array<Unit*, HatefulStrikeThreatSlots> threatRecipients{};
        std::size_t const candidateCount = std::min(rankedPlayers.size(), HatefulStrikeThreatSlots);
        SpellSchoolMask const school = GetSpellSchoolMask(strike);
        for (std::size_t i = 0; i < candidateCount; ++i)
        {
            Unit* player = rankedPlayers[i]->getTarget();
            if (!isMeleeCandidate(player))
                continue;

            threatRecipients[i] = player;
            if (i != 0 && !player->IsImmuneToDamage(school) &&
                (!target || player->GetHealth() > target->GetHealth()))
                target = player;
        }

        if (!target)
        {
            Unit* victim = caster->GetVictim();
            if (!isMeleeCandidate(victim) || victim->IsImmuneToDamage(school))
                return;

            target = victim;
        }

        // Cast success is independent of the hit result, so dodge or parry still grants threat.
        if (caster->CastSpell(target, SPELL_HATEFULSTRIKE, TRIGGERED_NONE) != SPELL_CAST_OK)
            return;

        for (Unit* player : threatRecipients)
            if (player && player->IsAlive())
                threat.addThreatDirectly(player, HatefulStrikeThreat, true);
    }
};

void AddSC_boss_patchwerk()
{
    Script* newScript = new Script;
    newScript->Name = "boss_patchwerk";
    newScript->GetAI = &GetNewAIInstance<boss_patchwerkAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<HatefulStrikePrimer>("spell_patchwerk_hatefulstrike");
}
