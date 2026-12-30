"""Client world records and derived companion stats for the popular 1.0.1 gems."""

from math import floor

import preview_gems_poe2 as review

# The auxiliary world export has no extract manifest. Pin the exact inputs.
WORLD = {
    "keywordpopups": "b73f644954ad26d86b8637432b250270c2f304c26d5619af5644c2abe39a6257",
    "playerminionintrinsicstats": "dbee1c72cbd856dddbaabdd04f65a4b0a501041b73870e71a160e0df20aa1519",
    "activeskillweaponrequirement": "4acaa3bcbf1870b9a300ac10a1786ad46bd15619ab1d6d44a3dd42d89d75a424",
    "supportgems": "5b49aaa8d73304af5dda23d5575a357a5e911a48e40e5fbd55691375e4f92a0b",
    "supportgemfamily": "28dfc56c7a9f3acc3e2ad33ed3535d8b3f1ff03aa8b6caf97ec44daa44c8adc4",
    "miniongemlevelscaling": "0fd01bcd9ce213d58506d9203cd32c19104c5e471ad05d61c7a4171d69c4bf98",
    "monstervarieties": "7e786a0697a30bf2be46defa8377b73b35721831fc7a887fbd4eaa6dde0c9c07",
    "monstertypes": "da09cef33268316daa9e1ce8d613209f014d5551dd5683f0cda3e702528b30ef",
    "defaultmonsterstats": "0724b21d3f1b4d39339c7f021e841214da74edd3a7c6e46e56e28b25eee64d3c",
}


def read_world(game, hashes):
    root = game.with_name(game.name + "-world")
    world = {}
    for table, digest in WORLD.items():
        path = review.table_path(table)
        world[table] = review.checked_rows(root, path, digest)
        hashes["world/" + path] = digest
    return world


WOLF = "WolfPounceSummonWolfPlayer"
SWARM = "RavenousSwarmPlayer"
MAGE = "SummonSkeletalStormMagesPlayer"
STORM = "CommandSkeletalStormMagePlayer"
SKELETON = "Metadata/Monsters/Skeletons/PlayerSummoned/SkeletonStormMagePlayerSummoned_"
SPIKE = "Metadata/Monsters/OfferingSpike/PainOfferingSpike"
MONSTERS = {
    WOLF: ("Metadata/Monsters/Wolves/WolfCompanionPlayerSummoned", "WolfLeapAttackMinion"),
    SWARM: ("Metadata/Monsters/Daemon/RavenousSwarmPlayer/RavenousSwarmPlayerSummoned", "RavenousSwarmAttack"),
    MAGE: (SKELETON, "ArcSkeletonMageMinion"),
    STORM: (SKELETON, "DeathStormSkeletonStormMageMinion"),
}


def lightning(source, row, actor_level):
    # PoB 0.26.0 Data/Misc.lua SkillDamageBaseEffectiveness, Modules/CalcTools.lua.
    # These monster spells are defined by sparse actor-level samples, not 40
    # player skill rows. Check against every client sample before interpolating.
    n = actor_level - 1
    factor = (3.885209 * source["BaseEffectiveness"] * (1 + source["IncrementalEffectiveness"] * n)
              * (1 + source["DamageIncrementalEffectiveness"]) ** n)
    return [max(1, floor(v * factor + .5)) for v in row["FloatStatsValues"]]


def companion_stats(tables, world):
    monsters = review.by_key(world["monstervarieties"], "Id", {SPIKE, *(m for m, _ in MONSTERS.values())})
    intrinsic = {r["Stat"]["Id"]: r["Value"] for r in world["playerminionintrinsicstats"]}
    revival, = [r["Definition"] for r in world["keywordpopups"] if r["Id"] == "Reviving"]
    if not intrinsic["global_always_hit"] or "1st [Minion] death starts the timer at 8 seconds" not in revival:
        raise ValueError("Review companion intrinsic stats or revival")
    types = review.by_key(world["monstertypes"], "Id", {m["MonsterType"]["Id"] for m in monsters.values()})
    scaling = review.by_key(world["miniongemlevelscaling"], "GemLevel", set(range(1, 41)))
    base = review.by_key(world["defaultmonsterstats"], "DisplayLevel",
                         {str(s["MinionLevel"]) for s in scaling.values()})
    ids = {s for _, s in MONSTERS.values()}
    granted = review.by_key(tables["grantedeffects"], "Id", ids)
    levels = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", ids)
    sets = review.by_key(tables["grantedeffectstatsets"], "Id", ids)
    stats = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", ids)
    output = {"PainOfferingPlayer": {
        n: {"minion_level": scaling[n]["MinionLevel"], "minion_maximum_life":
            base[str(scaling[n]["MinionLevel"])]["AllyLife"] * monsters[SPIKE]["LifeMultiplier"] // 100}
        for n in range(1, 41)}}
    for key, (monster_id, skill) in MONSTERS.items():
        monster = monsters[monster_id]
        kind = types[monster["MonsterType"]["Id"]]
        source = sets[skill]
        constants = dict(zip(review.ref_ids(source, "ConstantStats"), source["ConstantStatsValues"], strict=True))
        if skill not in review.ref_ids(monster, "GrantedEffects") or granted[skill]["StatSet"]["Id"] != skill:
            raise ValueError(f"Review companion action: {key}")
        if key in (MAGE, STORM):
            for sample in stats[skill].values():
                if lightning(source, sample, sample["ActorLevel"]) != sample["BaseResolvedValues"]:
                    raise ValueError(f"Review companion spell damage: {skill}")
        output[key] = {}
        for number in range(1, 41):
            level = scaling[number]["MinionLevel"]
            actor = base[str(level)]
            row = stats[skill][number if key == SWARM else 1]
            result = output[key][number] = dict(zip(review.ref_ids(row, "AdditionalStats"),
                                                    row["AdditionalStatsValues"], strict=True))
            # PoB Modules/CalcPerform.lua and CalcActiveSkill.lua use allied
            # monster life/damage and floor both ends of the physical spread.
            result.update(minion_movement_speed=monster["MovementSpeed"],
                          minion_maximum_attack_distance=monster["MaximumAttackDistance"],
                          minion_critical_damage_bonus_pct=intrinsic["base_critical_hit_damage_bonus"])
            result.update(minion_level=level, minion_maximum_life=actor["AllyLife"] * monster["LifeMultiplier"] // 100)
            if key in (MAGE, STORM):
                result.update(minion_revival_time_ms=8000, minion_cast_time_ms=granted[skill]["CastTime"],
                              minion_cooldown_ms=levels[skill][1]["Cooldown"],
                              minion_spell_crit_chance_pct=row["SpellCritChance"] / 100,
                              minion_life_as_energy_shield_pct=kind["EnergyShieldFromLife"])
                result.update(zip(review.ref_ids(row, "FloatStats"), lightning(source, row, level), strict=True))
                result.update(constants)
            else:
                damage = floor(actor["MinionDamage"]) * monster["DamageMultiplier"] / 100
                if not kind["BaseDamageIgnoresAttackSpeed"]:
                    damage *= monster["AttackSpeed"] / 1000
                spread = kind["DamageSpread"] / 100
                result.update(minion_attack_time_ms=monster["AttackSpeed"],
                              minion_attack_crit_chance_pct=round(monster["AttackCrit"] * 100, 4),
                              minion_minimum_physical_damage=floor(damage * (1 - spread)),
                              minion_maximum_physical_damage=floor(damage * (1 + spread)))
                if key == WOLF:
                    result.update(wolf_leap_cooldown_ms=levels[skill][1]["Cooldown"],
                                  wolf_leap_radius=constants["active_skill_base_area_of_effect_radius"],
                                  wolf_leap_added_time_by_distance_ms=constants["skill_added_attack_time_by_distance_ms"])
                else:
                    if "global_poison_on_hit" not in review.ref_ids(source, "ImplicitStats"):
                        raise ValueError("Review swarm poison")
                    result.update(global_poison_on_hit=1)
    return output
