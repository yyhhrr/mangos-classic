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
SDName: Boss_Loatheb
SD%Complete: 100
SDComment:
SDCategory: Naxxramas
EndScriptData

*/

#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/base/BossAI.h"
#include "Entities/TemporarySpawn.h"
#include "naxxramas.h"

enum
{
    SPELL_FUNGAL_BLOOM      = 29232,

    NPC_LOATHEB             = 16011,
    NPC_SPORE               = 16286,

    SPELLSET_LOATHEB        = 1601101,
    SPELLSET_LOATHEB_P2     = 1601102,
};

enum LoathebActions
{
    LOATHEB_SOFT_ENRAGE,
    LOATHEB_ACTION_MAX,
};

struct boss_loathebAI : public BossAI
{
    boss_loathebAI(Creature* creature) : BossAI(creature, LOATHEB_ACTION_MAX)
    {
        SetDataType(TYPE_LOATHEB);
        AddCombatAction(LOATHEB_SOFT_ENRAGE, 5min);
    }

    void Reset() override
    {
        ClearSpores();
        ClearFungalBloom();
        BossAI::Reset();
        m_creature->SetSpellList(SPELLSET_LOATHEB);
    }

    void EnterEvadeMode() override
    {
        if (IsReturningHome())
            return;

        ClearSpores();
        ClearFungalBloom();
        BossAI::EnterEvadeMode();
    }

    void JustDied(Unit* killer) override
    {
        ClearSpores();
        m_bloomRecipients.clear();
        BossAI::JustDied(killer);
    }

    void JustSummoned(Creature* summoned) override
    {
        if (summoned->GetEntry() != NPC_SPORE)
            return;

        if (!m_spores.insert(summoned->GetObjectGuid()).second)
            return;

        if (UnitAI* ai = summoned->AI())
            ai->SetReactState(REACT_PASSIVE);
        summoned->GetMotionMaster()->MoveFollow(m_creature, CONTACT_DISTANCE, 0.f);
    }

    void SummonedCreatureDespawn(Creature* summoned) override
    {
        m_spores.erase(summoned->GetObjectGuid());
    }

    void RecordFungalBloom(Player const& player)
    {
        if (m_creature->IsAlive() && m_creature->IsInCombat())
            m_bloomRecipients.insert(player.GetObjectGuid());
    }

    void ExecuteAction(uint32 action) override
    {
        switch (action)
        {
            case LOATHEB_SOFT_ENRAGE:
            {
                m_creature->SetSpellList(SPELLSET_LOATHEB_P2);
                DisableCombatAction(action);
                return;
            }
            default: break;
        }
    }

private:
    GuidSet m_spores;
    GuidSet m_bloomRecipients;

    void ClearSpores()
    {
        Map* map = m_creature->GetMap();
        GuidSet spores;
        spores.swap(m_spores);
        for (ObjectGuid guid : spores)
            if (Creature* spore = map->GetCreature(guid); spore && spore->IsTemporarySummon() && !map->IsInRemoveList(spore))
                static_cast<TemporarySpawn*>(spore)->UnSummon();
    }

    void ClearFungalBloom()
    {
        for (ObjectGuid guid : m_bloomRecipients)
            if (Player* player = m_creature->GetMap()->GetPlayer(guid))
                player->RemoveAurasDueToSpell(SPELL_FUNGAL_BLOOM);
        m_bloomRecipients.clear();
    }
};

// 29234 - Summon Spore
struct SummonLoathebSpore : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit const* caster = spell->GetCaster();
        if (effIdx != EFFECT_INDEX_0 || !caster || caster->GetEntry() != NPC_LOATHEB)
            return;

        // Use the opposite of the two room corners as Loatheb moves around the room.
        static Position const firstCorner(2951.f, -4016.f, 274.f);
        static Position const secondCorner(2870.f, -3978.f, 274.f);
        Position const& origin = caster->GetPosition();
        Position const& corner = origin.GetDistance2d(firstCorner) >= origin.GetDistance2d(secondCorner) ? firstCorner : secondCorner;
        spell->m_targets.setDestination(corner.x, corner.y, corner.z);
    }
};

// 29232 - Fungal Bloom
struct LoathebFungalBloom : public SpellScript
{
    void OnInit(Spell* spell) const override
    {
        for (SpellEffectIndex effIdx : {EFFECT_INDEX_0, EFFECT_INDEX_1, EFFECT_INDEX_2})
            spell->SetFilteringScheme(effIdx, true, SCHEME_CLOSEST);
    }

    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        Unit* target = spell->GetUnitTarget();
        Unit* spore = spell->GetCaster();
        if (effIdx != EFFECT_INDEX_0 || !target || !target->IsPlayer() || !spore || spore->GetEntry() != NPC_SPORE)
            return;

        Creature* boss = spore->GetMap()->GetCreature(spore->GetSpawnerGuid());
        if (auto* loatheb = boss ? dynamic_cast<boss_loathebAI*>(boss->AI()) : nullptr)
            loatheb->RecordFungalBloom(*static_cast<Player*>(target));
    }
};

// 29201 - Corrupted Mind
struct CorruptedMind : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        if (effIdx == EFFECT_INDEX_0)
        {
            if (Unit* target = spell->GetUnitTarget())
            {
                // This spell only works on players as it triggers spells that override spell class scripts
                if (!target->IsPlayer())
                    return;

                // Determine which sub-spell to trigger for each healing class
                uint32 spellId = 0;
                switch (target->getClass())
                {
                    case CLASS_PALADIN: spellId = 29196; break;
                    case CLASS_PRIEST: spellId = 29185; break;
                    case CLASS_SHAMAN: spellId = 29198; break;
                    case CLASS_DRUID: spellId = 29194; break;
                    default: break;
                }
                if (spellId != 0)
                    spell->GetCaster()->CastSpell(target, spellId, TRIGGERED_OLD_TRIGGERED, nullptr);
            }
        }
    }
};

void AddSC_boss_loatheb()
{
    Script* newScript = new Script;
    newScript->Name = "boss_loatheb";
    newScript->GetAI = &GetNewAIInstance<boss_loathebAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<CorruptedMind>("spell_loatheb_corrupted_mind");
    RegisterSpellScript<LoathebFungalBloom>("spell_loatheb_fungal_bloom");
    RegisterSpellScript<SummonLoathebSpore>("spell_loatheb_summon_spore");
}
