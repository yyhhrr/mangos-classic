/*
 * This file is part of the CMaNGOS Project. See AUTHORS file for Copyright information
 *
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

#include "Entities/Creature.h"
#include "Entities/Player.h"
#include "Maps/Map.h"
#include "Maps/GridMap.h"
#include "Movement/MoveSplineInit.h"
#include "Movement/MoveSpline.h"
#include "MotionGenerators/RandomMovementGenerator.h"
#include <algorithm>
#include <cmath>

void AbstractRandomMovementGenerator::Initialize(Unit& owner)
{
    owner.addUnitState(i_stateActive);

    m_pathFinder = std::make_unique<PathFinder>(&owner);

    // Client-controlled unit should have control removed
    if (const Player* controllingClientPlayer = owner.GetClientControlling())
        controllingClientPlayer->UpdateClientControl(&owner, false);
    // Non-client controlled unit with an AI should drop target
    else if (owner.AI())
    {
        owner.SetTarget(nullptr);
        owner.MeleeAttackStop(owner.GetVictim());
    }

    // Stop any previously dispatched splines no matter the source
    if (!owner.movespline->Finalized())
    {
        if (owner.IsClientControlled())
            owner.StopMoving(true);
        else
            owner.InterruptMoving();
    }
}

void AbstractRandomMovementGenerator::Finalize(Unit& owner)
{
    owner.clearUnitState(i_stateActive | i_stateMotion);

    // Stop any previously dispatched splines no matter the source: a client gets its control back on a stopped unit
    if (!owner.movespline->Finalized())
    {
        if (owner.IsClientControlled())
            owner.StopMoving(true);
        else
            owner.InterruptMoving();
    }

    // Client-controlled unit should have control restored
    if (const Player* controllingClientPlayer = owner.GetClientControlling())
        controllingClientPlayer->UpdateClientControl(&owner, true);
}

void AbstractRandomMovementGenerator::Interrupt(Unit& owner)
{
    owner.InterruptMoving();

    owner.clearUnitState(i_stateMotion);
}

void AbstractRandomMovementGenerator::Reset(Unit& owner)
{
    i_nextMoveTimer.Reset(0);

    Initialize(owner);
}

bool AbstractRandomMovementGenerator::Update(Unit& owner, const uint32& diff)
{
    if (!owner.IsAlive())
        return false;

    if (owner.hasUnitState(UNIT_STAT_NO_FREE_MOVE & ~i_stateActive))
    {
        i_nextMoveTimer.Update(diff);
        owner.clearUnitState(i_stateMotion);
        return true;
    }

    if (owner.movespline->Finalized())
    {
        i_nextMoveTimer.Update(diff);

        if (i_nextMoveTimer.Passed())
        {
            if (_setLocation(owner))
            {
                if (i_nextMoveCount > 1)
                    --i_nextMoveCount;
                else
                {
                    i_nextMoveCount = urand(1, i_nextMoveCountMax);
                    i_nextMoveTimer.Reset(urand(i_nextMoveDelayMin, i_nextMoveDelayMax));
                }
            }
            else
                i_nextMoveTimer.Reset(owner.HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PLAYER_CONTROLLED) ? 100 : 500);
        }
    }

    return true;
}

// Leave some room for changes in the riverbed between samples.
static constexpr float SWIM_WANDER_CLEARANCE = 0.05f;

// Water polygons can represent the surface. Pick a point around the original
// wander center instead, so successive moves never drift up to the mesh.
static bool PickSwimWanderPoint(TerrainInfo const& terrain, Vector3& point, float radius, float verticalRange, float height)
{
    float const angle = rand_norm_f() * 2.0f * M_PI_F;
    float const range = rand_norm_f() * radius;
    point.x += range * std::cos(angle);
    point.y += range * std::sin(angle);

    GridMapLiquidData liquid;
    if (!terrain.IsSwimmable(point.x, point.y, point.z, height + 2.0f * SWIM_WANDER_CLEARANCE, &liquid))
        return false;

    float const variation = verticalRange > 0.0f ? verticalRange : std::min(0.5f, radius * 0.1f);
    float const ceiling = liquid.level - height;
    if (ceiling - liquid.depth_level <= 0.5f)
        point.z = (liquid.depth_level + ceiling) * 0.5f;
    else
        point.z = std::clamp(point.z + frand(-variation, variation), liquid.depth_level + 0.25f, ceiling - 0.25f);
    return true;
}

// Swimming shortcuts can bypass the navmesh, and even a successful raycast
// on the seabed does not describe the volume above it. Check the actual
// linear spline, starting at the position MoveSplineInit::Launch will use.
static bool IsClearSwimPath(Map const& map, Vector3 from, PointsArray const& path, float height, bool wandering)
{
    if (path.size() < 2)
        return false;

    TerrainInfo const* terrain = map.GetTerrain();
    // Water in a WMO cave may already be underneath the outdoor heightfield.
    bool const belowTerrain = !wandering && terrain->GetHeightStatic(from.x, from.y, from.z, false) > from.z + 2.0f;
    for (size_t i = 1; i < path.size(); ++i)
    {
        Vector3 const& to = path[i];
        Vector3 const delta = to - from;
        float const length = delta.magnitude();
        if (!std::isfinite(length))
            return false;
        if (length < 0.001f)
            continue;

        // VMAP and dynamic LOS do not include the map heightfield. Sample it
        // at most half a yard apart, including the destination.
        if (!belowTerrain)
        {
            uint32 const steps = uint32(std::ceil(length * 2.0f));
            float previousExposure = 0.0f;
            for (uint32 step = wandering ? 0 : 1; step <= steps; ++step)
            {
                Vector3 const p = from + delta * (float(step) / steps);
                if (wandering)
                {
                    GridMapLiquidData liquid;
                    if (!terrain->IsSwimmable(p.x, p.y, p.z, height, &liquid))
                        return false;

                    // A swimmer already at the surface must be able to dive back down.
                    float const exposure = p.z + height + SWIM_WANDER_CLEARANCE - liquid.level;
                    if (step && p.z < liquid.depth_level + SWIM_WANDER_CLEARANCE)
                        return false;
                    if (step && exposure > 0.0f && (exposure >= previousExposure || step == steps))
                        return false;
                    previousExposure = exposure;
                }
                else if (terrain->GetHeightStatic(p.x, p.y, p.z, false) > p.z + 0.05f)
                    return false;
            }
        }

        // A clear head-height ray alone can pass over the edge of a reef.
        for (float offset : {std::min(0.25f, height * 0.25f), height * 0.5f, height})
            if (!map.IsInLineOfSight(from.x, from.y, from.z + offset, to.x, to.y, to.z + offset, false))
                return false;
        from = to;
    }
    return true;
}

int32 AbstractRandomMovementGenerator::_setLocation(Unit& owner)
{
    if (i_pathLength != 0.0f)
        m_pathFinder->setPathLengthLimit(i_pathLength);

    bool const swimFlee = i_stateActive == UNIT_STAT_FLEEING && owner.IsCreature() &&
        !owner.GetTransport() && owner.CanSwim() && owner.IsUnderwater();
    bool const swimWander = i_stateActive == UNIT_STAT_ROAMING && owner.IsCreature() && !owner.IsInCombat() &&
        !owner.GetTransport() && owner.CanSwim() && !owner.CanWalk() && !owner.CanFly() &&
        !static_cast<Creature const&>(owner).GetCreatureInfo()->HasFlag(CREATURE_EXTRA_FLAG_WALK_IN_WATER);
    // Try another direction before yielding to the normal movement retry timer.
    uint32 const attempts = (swimFlee || swimWander) ? 4 : 1;
    bool found = false;
    Vector3 const from(owner.GetPositionX(), owner.GetPositionY(), owner.GetPositionZ());
    auto& path = m_pathFinder->getPath();
    for (uint32 attempt = 0; attempt < attempts; ++attempt)
    {
        Vector3 point(i_x, i_y, i_z);
        if (swimWander)
        {
            if (!PickSwimWanderPoint(*owner.GetTerrain(), point, i_radius, i_verticalZ, owner.GetCollisionHeight()) ||
                (point - from).squaredMagnitude() < 0.01f)
                continue;
            path = {from, point};
        }
        else
        {
            m_pathFinder->ComputePathToRandomPoint(point, i_radius);
            if (m_pathFinder->getPathType() & PATHFIND_NOPATH)
                continue;
        }
        if ((swimFlee || swimWander) && !IsClearSwimPath(*owner.GetMap(), from, path, owner.GetCollisionHeight(), swimWander))
            continue;
        found = true;
        break;
    }
    if (!found)
        return 0;

    Movement::MoveSplineInit init(owner);
    init.MovebyPath(path);

    if (i_randomRunWander)
        init.SetWalk(urand(0, 99) >= 15);
    else
        init.SetWalk(i_walk);

    if (owner.IsSlowedInCombat())
        init.SetCombatSlowed(1.f - ((30.f - std::min(owner.GetHealthPercent(), 30.f)) * 1.67) / 100);

    int32 duration = init.Launch();

    if (duration)
        owner.addUnitState(i_stateMotion);

    return duration;
}

ConfusedMovementGenerator::ConfusedMovementGenerator(float x, float y, float z) :
    AbstractRandomMovementGenerator(UNIT_STAT_CONFUSED, UNIT_STAT_CONFUSED_MOVE, 500, 1500)
{
    i_radius = 2.5f;
    i_x = x;
    i_y = y;
    i_z = z;
}

ConfusedMovementGenerator::ConfusedMovementGenerator(const Unit& owner) :
    ConfusedMovementGenerator(owner.GetPositionX(), owner.GetPositionY(), owner.GetPositionZ())
{
}

WanderMovementGenerator::WanderMovementGenerator(Unit const& unit, float x, float y, float z, float radius, float verticalZ, bool walk) :
    AbstractRandomMovementGenerator(UNIT_STAT_ROAMING, UNIT_STAT_ROAMING_MOVE, 3000, 10000, 3, walk)
{
    i_x = x;
    i_y = y;
    i_z = z;
    i_radius = radius;
    i_verticalZ = verticalZ;
    if (unit.IsCreature())
        i_randomRunWander = static_cast<Creature const&>(unit).GetCreatureInfo()->HasFlag(CREATURE_EXTRA_FLAG_RUN_DURING_WANDER);
}

WanderMovementGenerator::WanderMovementGenerator(const Creature& npc) :
    AbstractRandomMovementGenerator(UNIT_STAT_ROAMING, UNIT_STAT_ROAMING_MOVE, 3000, 10000, 3)
{
    i_randomRunWander = npc.GetCreatureInfo()->HasFlag(CREATURE_EXTRA_FLAG_RUN_DURING_WANDER);
    npc.GetRespawnCoord(i_x, i_y, i_z, nullptr, &i_radius);
}

void WanderMovementGenerator::Finalize(Unit& owner)
{
    AbstractRandomMovementGenerator::Finalize(owner);

    if (owner.GetTypeId() == TYPEID_UNIT)
        static_cast<Creature&>(owner).SetWalk(!owner.hasUnitState(UNIT_STAT_RUNNING_STATE), false);
}

void WanderMovementGenerator::Interrupt(Unit& owner)
{
    AbstractRandomMovementGenerator::Interrupt(owner);

    if (owner.GetTypeId() == TYPEID_UNIT)
        static_cast<Creature&>(owner).SetWalk(!owner.hasUnitState(UNIT_STAT_RUNNING_STATE), false);
}

void WanderMovementGenerator::AddToRandomPauseTime(int32 waitTimeDiff, bool force)
{
    if (force)
        i_nextMoveTimer.Reset(waitTimeDiff);
    else if (!i_nextMoveTimer.Passed())
    {
        // creature is stopped already
        // Prevent <= 0, the code in Update requires to catch the change from moving to not moving
        int32 newWaitTime = i_nextMoveTimer.GetExpiry() + waitTimeDiff;
        i_nextMoveTimer.Reset(newWaitTime > 0 ? newWaitTime : 1);
    }
}

TimedWanderMovementGenerator::TimedWanderMovementGenerator(Unit const& npc, uint32 timer, float radius, float verticalZ)
    : TimedWanderMovementGenerator(npc, timer, npc.GetPositionX(), npc.GetPositionY(), npc.GetPositionZ(), radius, verticalZ)
{

}

TimedWanderMovementGenerator::TimedWanderMovementGenerator(Unit const& unit, uint32 timer, float x, float y, float z, float radius, float verticalZ, bool walk)
    : WanderMovementGenerator(unit, x, y, z, radius, verticalZ, walk), m_durationTimer(timer)
{

}

bool TimedWanderMovementGenerator::Update(Unit& owner, const uint32& diff)
{
    m_durationTimer.Update(diff);
    if (m_durationTimer.Passed())
        return false;

    return WanderMovementGenerator::Update(owner, diff);
}

FleeingMovementGenerator::FleeingMovementGenerator(Unit const& source) :
    AbstractRandomMovementGenerator(UNIT_STAT_FLEEING, UNIT_STAT_FLEEING_MOVE, 500, 1500)
{
    source.GetPosition(i_x, i_y, i_z);
    i_pathLength = 30;
    i_walk = false;
}

#define MIN_QUIET_DISTANCE 28.0f
#define MAX_QUIET_DISTANCE 43.0f

int32 FleeingMovementGenerator::_setLocation(Unit& owner)
{
    float dist_from_source = owner.GetDistance(i_x, i_y, i_z);

    if (dist_from_source < MIN_QUIET_DISTANCE)
        i_radius = frand(0.4f, 1.3f) * (MIN_QUIET_DISTANCE - dist_from_source);
    else if (dist_from_source > MAX_QUIET_DISTANCE)
        i_radius = frand(0.4f, 1.0f) * (MAX_QUIET_DISTANCE - MIN_QUIET_DISTANCE);
    else    // we are inside quiet range
        i_radius = frand(0.6f, 1.2f) * (MAX_QUIET_DISTANCE - MIN_QUIET_DISTANCE);

    return AbstractRandomMovementGenerator::_setLocation(owner);
}

void PanicMovementGenerator::Initialize(Unit& owner)
{
    owner.addUnitState(UNIT_STAT_PANIC);

    FleeingMovementGenerator::Initialize(owner);
}

void PanicMovementGenerator::Finalize(Unit& owner)
{
    owner.clearUnitState(UNIT_STAT_PANIC);

    // Since two fleeing mmgens are mutually exclusive, we are also responsible for the removal of that flag, nobody will clear this for us
    owner.RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_FLEEING);

    FleeingMovementGenerator::Finalize(owner);

    if (owner.AI())
        owner.AI()->TimedFleeingEnded();
}

void PanicMovementGenerator::Interrupt(Unit& owner)
{
    FleeingMovementGenerator::Interrupt(owner);

    if (owner.AI())
        owner.AI()->TimedFleeingEnded();
}

bool PanicMovementGenerator::Update(Unit& owner, const uint32& diff)
{
    m_fleeingTimer.Update(diff);
    if (m_fleeingTimer.Passed())
        return false;

    return FleeingMovementGenerator::Update(owner, diff);
}
