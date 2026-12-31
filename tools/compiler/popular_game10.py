"""Build the additional ranked skills and supports from reviewed 1.0.1 client rows."""

import batch_game10 as batch
import popular_world_game10 as world_data
from popular_catalog_game10 import CATALOG
from popular_text_game10 import HELP

review = batch.review
ids = review.ref_ids
ITEM_IDS = {key: row.item for key, row in CATALOG.items()}

# Each condition is tied to the client set/effect, not the ordinal of a UI tab.
CONDITIONS = {
    "ChargedArcBoltsPlayer": "Trigger Charged Bolts",
    "TriggeredIntimidateShockwavePlayer": "Release the Intimidate shockwave",
    "AncestralCryShockwavePlayer": "An empowered slam hits",
    "AncestralCryProjectilePlayer": "An empowered slam releases projectiles",
    "SlicingWindsShockwavePlayer": "Release a Wind Wave",
    "EngulfedInDarknessPlayer": "Collect a Darkness remnant",
    "ShadowAssaultShadeStabPlayer": "A Shade strikes",
    "IncendiaryShotPlayer": "Fire a loaded Incendiary Shot",
    "SupportWolfPouncePlayer": "Socket a triggerable Mark",
    "WolfPounceMarkPlayer": "Apply the wolf Mark",
    "WolfPounceSummonWolfPlayer": "Summon wolves from the marked enemy",
    "ReadiedStancePlayer": "Enter Readied Stance",
    "IceTippedArrowsIceFragmentPlayer": "Release Ice Fragments",
    "CommandSkeletalStormMagePlayer": "Command a Skeletal Storm Mage",
    "TriggeredBladePillarPlayer": "Trigger a Blade Pillar",
    "SupportBlasphemyPlayer": "Socket a Curse",
    "ConvalescenceActivePlayer": "Activate Convalescence",
    "DefianceBannerPlayer": "Place Defiance Banner",
    "SupportMirageArcherPlayer": "Socket a compatible ranged attack",
    "MirageArcherSpawnPlayer": "Create a Mirage",
    "DreadBannerPlayer": "Place Dread Banner",
    "MagmaSprayPlayer": "Trigger Magma Spray",
    "HeraldOfBloodExplosionPlayer": "Kill a bleeding enemy",
    "GasArrowGasDegenPlayer": "Inside the gas cloud",
    "GasArrowGasExplosionPlayer": "Ignite the gas cloud",
    "SunderShockwavePlayer": "Sunder releases a shockwave",
    "BladeOfNightStealthPlayer": "Ambush from Stealth",
    "BladeOfNightStealthProjectionPlayer": "Project a blade from Stealth",
    "CometFireInfusionPlayer": "Consuming a Fire Infusion",
    "OilGrenadeOilGroundPlayer": "On oily ground",
    "EarthshatterSpikePlayer": "Shatter a spike",
    "ShadowAssaultFinalStrikePlayer": "Perform the final strike",
    "EtherealKnivesStealthPlayer": "Throw from Stealth",
    "IncendiaryShotConePlayer": "Hit with the cone",
    "EntangleVinePlayer": "Hit with a vine",
    "FrostWallInfusedPlayer": "Consuming a Lightning Infusion",
    "GladiatorsProwessExplodePlayer": "Release the explosion",
    "GladiatorsProwessSandSlashPlayer": "Launch Sand Disks",
    "BladeVortexStormPlayer": "Hit with a rotating blade",
    "BladeVortexDisplayOnlyDoNotEdit": "Blade Vortex display only",
    "EarthrendReadiedPlayer": "Use from Readied Stance",
    "TriggeredBladePillarZapPlayer": "Charged blade",
    "FirestormColdInfusionPlayer": "Consuming a Cold Infusion",
    "FirestormLightningInfusionPlayer": "Consuming a Lightning Infusion",
    "ForgeHammerFissurePlayer": "Hit with a fissure",
    "ForgeHammerRecallPlayer": "Recall the hammer",
    "TornadoShotNovaPlayer": "Fire through a tornado",
    "ChannelledBloodiedBladeExplodePlayer": "Release the explosion",
}


def resolved(row):
    floats, extras = ids(row, "FloatStats"), ids(row, "AdditionalStats")
    if (set(ids(row, "InterpolationBases")) - {"DamageValue", "DamageValuePerMinute"}
            or len(ids(row, "InterpolationBases")) != len(floats)
            or ids(row, "StatInterpolations") != ["EXPONENTIAL"] * len(floats) + ["CONSTANT"] * len(extras)):
        raise ValueError(f"Review client interpolation: {row['StatSet']}")
    # DamageValuePerMinute is already per minute, not damage per hit.
    return dict(zip(floats + extras, row["BaseResolvedValues"] + row["AdditionalStatsValues"], strict=True))


def compile_set(ordinal, effect, set_id, types, name, companions):
    granted_id = effect["granted"]["Id"]
    source, stats = effect["sets"][set_id]
    base, primary = next(iter(effect["sets"].values()))
    inherited = ordinal > 1
    ignored = set(ids(source, "IgnoredStats"))
    constants, implicit = {}, {}
    for layer in ([base, source] if inherited else [source]):
        # A redefined radius or conversion belongs to the child set. Summing
        # duplicates would double Earthshatter and give Forge Hammer 100% fire.
        constants.update((key, value) for key, value in zip(ids(layer, "ConstantStats"),
                         layer["ConstantStatsValues"], strict=True) if layer is source or key not in ignored)
        implicit.update((key, None) for key in ids(layer, "ImplicitStats") if layer is source or key not in ignored)
    if set(stats) != set(effect["levels"]):
        raise ValueError(f"Incomplete client levels: {set_id}")
    levels, names, values = {}, {}, {}
    for number, row in sorted(stats.items()):
        current = effect["levels"][number]
        if row["ActorLevel"] != current["ActorLevel"] or granted_id not in ids(row, "GrantedEffects"):
            raise ValueError(f"Wrong client row: {set_id}/{number}")
        parent = primary[number]
        named = resolved(row)
        if inherited:
            named.update((key, value) for key, value in resolved(parent).items() if key not in ignored)
        else:
            if granted_id in companions:
                named.update(companions[granted_id][number])
            if current["AttackTime"]:
                named["base_attack_time_ms"] = current["AttackTime"]
            if current["unknown_6"]:
                named["additional_weapon_base_attack_time_ms"] = current["unknown_6"]
        names.update(dict.fromkeys(named))
        values[number] = named
        level = levels[str(number)] = {"actorLevel": row["ActorLevel"]}
        raw = row["BaseMultiplier"]
        if inherited and not source["UseSetAttackMulti"] and raw == 0:
            raw = parent["BaseMultiplier"]
        if (raw or "Attack" in types) and "base_deal_no_damage" not in implicit:
            level["baseMultiplier"] = (10_000 + raw) / 10_000
        crit = row["SpellCritChance"] + row["AttackCritChance"]
        if inherited:
            crit += parent["SpellCritChance"] + parent["AttackCritChance"]
        if crit:
            level["critChance"] = crit / 100
    # Shock and Awe changes stat names at level 3. Bloodied Blade loses
    # a modifier at 8. Only implicit flags may trail the numeric positions.
    for number, named in values.items():
        levels[str(number)].update(values=[named.get(stat, 0) for stat in names], statInterpolation=[1] * len(names))
    flags = {flag.lower(): True for flag in ("Attack", "Melee", "Projectile", "Spell") if flag in types}
    if "is_area_damage" in implicit or ("Area" in types and "Projectile" not in types):
        flags["area"] = True
    active = effect["active"] or {}
    scope = active.get("Id", "gem_stat_descriptions")
    if (active.get("StatDescription") or "").endswith("/statset_0.csd"):
        scope += f"_statset_{ordinal - 1}"
    return {
        "index": ordinal + int(granted_id == "IncendiaryShotPlayer"), "label": (source["Label"] or {}).get("Id", name),
        "levels": levels, "baseEffectiveness": source["BaseEffectiveness"],
        "incrementalEffectiveness": source["IncrementalEffectiveness"],
        "damageIncrementalEffectiveness": source["DamageIncrementalEffectiveness"],
        "statDescriptionScope": scope, "baseFlags": flags, "constantStats": [[k, v] for k, v in constants.items()],
        "stats": [*names, *implicit],
    }


def compile_effect(rows, effect, requirements, attrs, weapons, family, companions):
    granted, active = effect["granted"], effect["active"]
    effect_id = granted["Id"]
    if set(effect["levels"]) != set(requirements):
        raise ValueError(f"Wrong calculation levels: {effect_id}")
    name = active["DisplayedName"] if active else rows["base"]["Name"]
    types = list(ids(active, "ActiveSkillTypes")) if active else []
    if "Hit" in types and "Damage" not in types:
        types.append("Damage")
    sets = [compile_set(i, effect, s, types, name, companions) for i, s in enumerate(effect["sets"], 1)]
    weapon = ((active or {}).get("WeaponRequirements") or {}).get("Id")
    classes = weapons[weapon] if weapon else [v["Id"] for v in ids(granted, "SupportWeaponRestrictions")]
    result = batch.pack_effect(rows, effect, requirements, attrs, name, types, sets, classes, family)
    if active:
        result.update(weaponRequirement=weapon, minionSkillTypes=ids(active, "MinionActiveSkillTypes"))
    if effect_id == "PainOfferingPlayer":
        result["source"].update(monsterVariety=world_data.SPIKE)
    if effect_id in world_data.MONSTERS:
        monster, skill = world_data.MONSTERS[effect_id]
        result["source"].update(monsterVariety=monster, minionGrantedEffect=skill)
    for n, raw in effect["levels"].items():
        level = result["levels"][str(n)]
        if raw["AttackTime"]:
            level["attackTime"] = raw["AttackTime"]
        if raw["unknown_6"]:
            level["addedAttackTime"] = raw["unknown_6"]
    return result


def references(rows, effects):
    result = []
    for i, (effect_id, raw) in enumerate(rows["effects"].items()):
        owner = raw["active"] or next(iter(rows["effects"].values()))["active"]
        source = {"file": review.table_path("activeskills"), "field": "Description",
                  "key": owner["Id"]} if owner else None
        if i:
            result.append({"field": f"additionalGrantedEffectId{i}", "ref": effect_id,
                           "where": review.table_path("gemeffects"), "grantedEffectId": effect_id,
                           "condition": CONDITIONS[effect_id], "conditionSource": source})
        for j, set_id in enumerate(list(raw["sets"])[1:], 1):
            result.append({"field": f"additionalStatSet{j}", "ref": set_id,
                           "statSet": effects[i]["statSets"][j]["index"],
                           "where": review.table_path("grantedeffects"), "grantedEffectId": effect_id,
                           "condition": CONDITIONS[set_id], "conditionSource": source})
    return result


def compile_gem(key, rows, progression, world, companions):
    entry = CATALOG[key]
    if (batch.fingerprint(rows) != entry.fingerprint or tuple(rows["effects"]) != entry.effects
            or (rows["base"]["Name"], rows["baseKo"]["Name"], rows["skill"]["GemColour"])
            != (entry.name, entry.korean, entry.colour)):
        raise ValueError(f"Review changed 1.0.1 client gem: {key}")
    skill, variant = rows["skill"], rows["variant"]
    support = key.startswith("sup.")
    attrs = {alias: skill[field + "RequirementPercent"] for alias, field in
             (("reqStr", "Strength"), ("reqDex", "Dexterity"), ("reqInt", "Intelligence"))}
    maximum = 1 if support else max(progression)
    requirements = {1: skill["MinLevelReq"]} if support else {
        i: max(skill["MinLevelReq"], progression[min(i, maximum)]) for i in range(1, 41)}
    family, family_name, grade = [], None, None
    if support:
        support_row, = [s for s in world["supportgems"] if (s["SkillGem"] or {}).get("Id", {}).get("Id") == entry.item]
        family = ids(support_row, "Family")
        family_name, = [row["Text"] for row in world["supportgemfamily"] if row["Id"] in family]
        grade = {2: "II", 3: "III"}[skill["Tier"]]
    weapons = {s["Id"]: [v["Id"] for v in ids(s, "WieldableClasses")] for s in world["activeskillweaponrequirement"]}
    effects = [compile_effect(rows, e, requirements, attrs, weapons, family, companions)
               for e in rows["effects"].values()]
    if effects[0]["support"] != support:
        raise ValueError(f"Unexpected support: {key}")
    tags = ids(variant, "GemTags")
    types = effects[0]["skillTypes"]
    kind = {"S11": "Support", "S3": "Spell", "S7": "Attack"}.get(entry.shape, "Buff")
    if entry.shape == "S13":
        kind = next((t for t in ("Warcry", "Offering", "Attack", "Buff") if t in types), "Buff")
    hidden = {"grants_active_skill", "support", "strength", "dexterity", "intelligence", kind.lower()}
    help_ko, detail = HELP[key]
    return {
        "name": entry.name, "nameKo": entry.korean, "contentId": key, "shape": entry.shape,
        "displayGrade": grade, "defaultInput": entry.control, "ready": True, "gemType": kind,
        "source": {"file": review.table_path("skillgems"), "key": entry.item, "gameId": entry.item,
                   "variantId": variant["Id"], "grantedEffectId": variant["GrantedEffect"]["Id"],
                   "Tier": skill["CraftingLevel"], "gemFamily": family_name},
        "tags": tags, "tagString": ", ".join("AoE" if t == "area" else t.title() for t in tags if t not in hidden),
        "attributeMultipliers": attrs, "naturalMaxLevel": maximum, "calculationLevelCount": len(requirements),
        "references": references(rows, effects), "missingInSource": [], "helpKo": help_ko,
        ("effectKo" if support else "qualityHelpKo"): detail, "effects": effects,
    }


def build_all(tables, game, extra, hashes):
    sources = batch.index_sources(tables, game, hashes, ITEM_IDS)
    progression = batch.gem_progression(extra, hashes)
    world = world_data.read_world(game, hashes)
    companions = world_data.companion_stats(tables, world)
    return {key: compile_gem(key, batch.selected_rows(key, sources, ITEM_IDS), progression, world, companions)
            for key in CATALOG}
