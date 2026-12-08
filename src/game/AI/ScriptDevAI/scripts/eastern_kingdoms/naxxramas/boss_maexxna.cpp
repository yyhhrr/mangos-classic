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
SDName: Boss_Maexxna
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
    SPELL_DOUBLE_ATTACK         = 19818,

    // Web Wrap spells
    SPELL_WEB_WRAP_200          = 28618,
    SPELL_WEB_WRAP_300          = 28619,
    SPELL_WEB_WRAP_400          = 28620,
    SPELL_WEB_WRAP_500          = 28621,
    SPELL_WEBWRAP_STUN          = 28622,                    // Triggered by spells 28618 - 28621
    SPELL_WEB_WRAP_SUMMON       = 28627,
    SPELL_CLEAR_WEB_WRAP_TARGET = 28628,
    SPELL_CLEAR_WEB_WRAP_SELF   = 28629,
    SPELL_SELF_STUN             = 29826,                    // Spell Id unsure
    SPELL_KILL_WEBWRAP          = 29108,

    NPC_WEB_WRAP                = 16486,
    NPC_SPIDERLING              = 17055,
};

static constexpr size_t MAX_PLAYERS_WEB_WRAP = 3;
static constexpr float WEB_WRAP_ARRIVAL_RADIUS = 4.f;
static constexpr auto WEB_WRAP_PULL_TIMEOUT = std::chrono::seconds(6);
static constexpr auto WEB_WRAP_TELEPORT_TIMEOUT = std::chrono::seconds(3);

static void RemoveWebWrapAuras(Unit& player)
{
    for (uint32 spellId : {SPELL_WEB_WRAP_200, SPELL_WEB_WRAP_300, SPELL_WEB_WRAP_400, SPELL_WEB_WRAP_500,
                          SPELL_WEB_WRAP_SUMMON, SPELL_WEBWRAP_STUN})
        player.RemoveAurasDueToSpell(spellId);
}

/*###################
#   npc_web_wrap
###################*/

// This NPC is summoned by the web wrapped player and act as a visual target for other raid members to free the player
struct npc_web_wrapAI : public ScriptedAI
{
    npc_web_wrapAI(Creature* creature) : ScriptedAI(creature) { Reset(); }

    void Reset() override
    {
        SetCombatMovement(false);
        DoCastSpellIfCan(m_creature, SPELL_SELF_STUN, CAST_TRIGGERED);
    }

    void JustDied(Unit* /*killer*/) override
    {
        // Remove polymporph and DoT auras from web wrapped player
        if (Unit* spawner = m_creature->GetSpawner())
        {
            if (spawner->IsAlive())
                DoCastSpellIfCan(spawner, SPELL_CLEAR_WEB_WRAP_TARGET, CAST_TRIGGERED);
        }
        m_creature->ForcedDespawn(5000);
    }

};

/*###################
#   boss_maexxna
###################*/

struct boss_maexxnaAI : public BossAI
{
    boss_maexxnaAI(Creature* creature) : BossAI(creature, 0), m_instance(static_cast<ScriptedInstance*>(creature->GetInstanceData()))
    {
        SetDataType(TYPE_MAEXXNA);
    }

    ScriptedInstance* m_instance;

    struct Wrap
    {
        Position anchor;
        TimePoint deadline;
        ObjectGuid cocoon;
        bool stunned = false;
        bool correctedPosition = false;
    };

    std::map<ObjectGuid, Wrap> m_wraps;
    GuidSet m_spiderlings;

    void Reset() override
    {
        ClearEncounterSummons();
        BossAI::Reset();
        DoCastSpellIfCan(nullptr, SPELL_DOUBLE_ATTACK, CAST_TRIGGERED | CAST_AURA_NOT_PRESENT);
    }

    void EnterEvadeMode() override
    {
        if (IsReturningHome())
            return;

        ClearEncounterSummons();
        BossAI::EnterEvadeMode();
    }

    void JustDied(Unit* killer) override
    {
        ClearEncounterSummons();
        BossAI::JustDied(killer);
    }

    void JustSummoned(Creature* summoned) override
    {
        if (summoned->GetEntry() == NPC_SPIDERLING)
        {
            m_spiderlings.insert(summoned->GetObjectGuid());
            summoned->SetInCombatWithZone();
        }
        else if (summoned->GetEntry() == NPC_WEB_WRAP)
        {
            auto wrap = m_wraps.find(summoned->GetSpawnerGuid());
            if (wrap != m_wraps.end() && !wrap->second.cocoon)
                wrap->second.cocoon = summoned->GetObjectGuid();
            else
                DespawnSummon(summoned->GetObjectGuid());
        }
    }

    void SummonedJustReachedHome(Creature* summoned) override
    {
        if (summoned->GetEntry() == NPC_SPIDERLING)
            DespawnSummon(summoned->GetObjectGuid());
    }

    void SummonedCreatureDespawn(Creature* summoned) override
    {
        m_spiderlings.erase(summoned->GetObjectGuid());
    }

    bool CanWrap(Unit const& target) const
    {
        return m_instance && m_instance->GetData(TYPE_MAEXXNA) == IN_PROGRESS && target.IsPlayer() && target.IsAlive() &&
            &target != m_creature->GetVictim() && m_creature->IsWithinLOSInMap(&target) &&
            !target.HasAura(SPELL_WEBWRAP_STUN) && !target.HasAura(SPELL_WEB_WRAP_SUMMON) && !m_wraps.count(target.GetObjectGuid());
    }

    void BeginWebWrap(Unit& player, Unit& anchor, uint32 pullSpell)
    {
        if (!CanWrap(player))
            return;

        auto const now = m_creature->GetMap()->GetCurrentClockTime();
        Position const destination(anchor.GetPositionX(), anchor.GetPositionY(), anchor.GetPositionZ(), anchor.GetOrientation());
        m_wraps.emplace(player.GetObjectGuid(), Wrap{destination, now + WEB_WRAP_PULL_TIMEOUT, ObjectGuid()});
        if (anchor.CastSpell(&player, pullSpell, TRIGGERED_OLD_TRIGGERED) != SPELL_CAST_OK)
            ReleaseWebWrap(player.GetObjectGuid(), &player);
    }

    void ReceiveAIEvent(AIEventType eventType, Unit* /*sender*/, Unit* invoker, uint32 /*miscValue*/) override
    {
        if (eventType == AI_EVENT_CUSTOM_A && invoker && invoker->IsPlayer())
            ReleaseWebWrap(invoker->GetObjectGuid(), invoker);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!m_wraps.empty())
            UpdateWebWraps();
        BossAI::UpdateAI(diff);
    }

private:
    void DespawnSummon(ObjectGuid guid)
    {
        Map* map = m_creature->GetMap();
        if (Creature* summon = map->GetCreature(guid); summon && summon->IsTemporarySummon() && !map->IsInRemoveList(summon))
            static_cast<TemporarySpawn*>(summon)->UnSummon();
    }

    void ReleaseWebWrap(ObjectGuid guid, Unit* player)
    {
        auto wrap = m_wraps.find(guid);
        if (wrap == m_wraps.end())
            return;

        ObjectGuid const cocoon = wrap->second.cocoon;
        m_wraps.erase(wrap);
        if (player)
            RemoveWebWrapAuras(*player);
        if (cocoon)
            DespawnSummon(cocoon);
    }

    void ClearEncounterSummons()
    {
        while (!m_wraps.empty())
        {
            ObjectGuid const guid = m_wraps.begin()->first;
            ReleaseWebWrap(guid, m_creature->GetMap()->GetPlayer(guid));
        }

        GuidSet spiderlings;
        spiderlings.swap(m_spiderlings);
        for (ObjectGuid guid : spiderlings)
            DespawnSummon(guid);
    }

    void UpdateWebWraps()
    {
        Map* map = m_creature->GetMap();
        auto const now = map->GetCurrentClockTime();
        for (auto it = m_wraps.begin(); it != m_wraps.end();)
        {
            auto& [guid, wrap] = *it++;
            Player* player = map->GetPlayer(guid);
            if (!player || !player->IsAlive())
            {
                ReleaseWebWrap(guid, player);
                continue;
            }

            bool const stunned = player->HasAura(SPELL_WEBWRAP_STUN);
            if (wrap.cocoon)
            {
                Creature const* cocoon = map->GetCreature(wrap.cocoon);
                if (!stunned || !player->HasAura(SPELL_WEB_WRAP_SUMMON) || !cocoon || !cocoon->IsAlive())
                    ReleaseWebWrap(guid, player);
                continue;
            }

            UpdatePendingWrap(guid, wrap, *player, stunned, now);
        }
    }

    void UpdatePendingWrap(ObjectGuid guid, Wrap& wrap, Player& player, bool stunned, TimePoint now)
    {
        if (wrap.stunned && !stunned)
        {
            ReleaseWebWrap(guid, &player);
            return;
        }

        wrap.stunned = stunned;
        auto const& anchor = wrap.anchor;
        if (stunned && !player.IsBeingTeleported() && player.IsWithinDist3d(anchor.x, anchor.y, anchor.z, WEB_WRAP_ARRIVAL_RADIUS))
        {
            // The player owns the cocoon. The original caster receives the summon callback.
            if (player.CastSpell(nullptr, SPELL_WEB_WRAP_SUMMON, TRIGGERED_OLD_TRIGGERED, nullptr, nullptr, m_creature->GetObjectGuid()) != SPELL_CAST_OK || !wrap.cocoon)
                ReleaseWebWrap(guid, &player);
        }
        else if (now >= wrap.deadline)
        {
            if (stunned && !wrap.correctedPosition && !player.IsBeingTeleported())
            {
                // A missed knockback should still place the wrapped player at the wall.
                wrap.correctedPosition = true;
                wrap.deadline = now + WEB_WRAP_TELEPORT_TIMEOUT;
                player.NearTeleportTo(anchor.x, anchor.y, anchor.z, player.GetOrientation(), true);
            }
            else
                ReleaseWebWrap(guid, &player);
        }
    }
};

struct npc_invisible_manAI : public ScriptedAI
{
    npc_invisible_manAI(Creature* creature) : ScriptedAI(creature) { SetReactState(REACT_PASSIVE); }
};

// 28673 - Web Wrap
struct WebWrapMaexxna : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* caster = spell->GetCaster();
        auto* maexxna = caster ? dynamic_cast<boss_maexxnaAI*>(caster->AI()) : nullptr;
        if (!maexxna)
            return;

        std::array<uint32, 6> anchorSpells{29280, 29281, 29282, 29283, 29285, 29287};
        std::vector<Unit*> unitList;
        caster->SelectAttackingTargets(unitList, ATTACKING_TARGET_ALL_SUITABLE, 0, nullptr, SELECT_FLAG_PLAYER | SELECT_FLAG_SKIP_TANK);
        std::erase_if(unitList, [&](Unit* target) { return !maexxna->CanWrap(*target); });
        std::shuffle(unitList.begin(), unitList.end(), *GetRandomGenerator());
        std::shuffle(anchorSpells.begin(), anchorSpells.end(), *GetRandomGenerator());
        for (size_t i = 0, count = std::min(unitList.size(), MAX_PLAYERS_WEB_WRAP); i < count; ++i)
            unitList[i]->CastSpell(nullptr, anchorSpells[i], TRIGGERED_OLD_TRIGGERED);
    }
};

// 29280, 29281, 29282, 29283, 29285, 29287 - Web Wrap
struct WebWrapMessage : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex /*effIdx*/) const override
    {
        Unit* player = spell->GetCaster();
        Unit* anchor = spell->GetUnitTarget();
        if (!player || !anchor)
            return;

        auto* instance = dynamic_cast<instance_naxxramas*>(player->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_MAEXXNA, true) : nullptr;
        auto* maexxna = boss ? dynamic_cast<boss_maexxnaAI*>(boss->AI()) : nullptr;
        if (!maexxna)
            return;

        float const dist = player->GetDistance(anchor, true, DIST_CALC_NONE);
        uint32 spellId = SPELL_WEB_WRAP_500;
        if (dist <= 20.f)
            spellId = SPELL_WEB_WRAP_200;
        else if (dist <= 30.f)
            spellId = SPELL_WEB_WRAP_300;
        else if (dist <= 40.f)
            spellId = SPELL_WEB_WRAP_400;
        maexxna->BeginWebWrap(*player, *anchor, spellId);
    }
};

// 28628, 28629 - Clear Web Wrap 
struct ClearWebWrap : public SpellScript
{
    void OnEffectExecute(Spell* spell, SpellEffectIndex effIdx) const override
    {
        // Clear Web Wrap
        if (effIdx == EFFECT_INDEX_0)
        {
            Unit* unitTarget = spell->GetUnitTarget();
            switch (spell->m_spellInfo->Id)
            {
                case SPELL_CLEAR_WEB_WRAP_TARGET:   // Clear Web Wrap (Maexxna: clear effects on player)
                {
                    if (unitTarget && unitTarget->IsPlayer())
                        RemoveWebWrapAuras(*unitTarget);
                    break;
                }
                case SPELL_CLEAR_WEB_WRAP_SELF:     // Clear Web Wrap (Maexxna: kill Web Wrap NPC)
                {
                    if (unitTarget && unitTarget->GetTypeId() == TYPEID_UNIT)
                        unitTarget->CastSpell(nullptr, SPELL_KILL_WEBWRAP, TRIGGERED_OLD_TRIGGERED);  // Kill Web Wrap
                    break;
                }
                default:
                    break;
            }
        }
    }
};

void AddSC_boss_maexxna()
{
    Script* newScript = new Script;
    newScript->Name = "boss_maexxna";
    newScript->GetAI = &GetNewAIInstance<boss_maexxnaAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "npc_web_wrap";
    newScript->GetAI = &GetNewAIInstance<npc_web_wrapAI>;
    newScript->RegisterSelf();

    newScript = new Script;
    newScript->Name = "npc_invible_man";
    newScript->GetAI = &GetNewAIInstance<npc_invisible_manAI>;
    newScript->RegisterSelf();

    RegisterSpellScript<WebWrapMaexxna>("spell_web_wrap_maexxna");
    RegisterSpellScript<WebWrapMessage>("spell_web_wrap_message");
    RegisterSpellScript<ClearWebWrap>("spell_clear_web_wrap");
}
