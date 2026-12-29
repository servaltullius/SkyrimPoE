"""Actor의 기반 클래스 함수를 Actor 포인터로 바로 부르는 코드를 막는다.

AE 1.6.629부터 Actor 안의 MagicTarget, ActorValueOwner, ActorState 자리가 8바이트 밀렸다. SE와 AE를 함께 켜고 빌드하면
actor->GetActorValue(...)는 SE 자리로 컴파일되고, 경고 없이 AE에서 튕긴다. AsActorValueOwner() 같은 접근자를 거쳐야 한다.
"""
import re
from pathlib import Path

SOURCES = Path(__file__).resolve().parents[2] / "plugin" / "src"
BASES = {
    "ActorValueOwner": ("GetActorValue", "GetPermanentActorValue", "GetBaseActorValue", "SetBaseActorValue", "ModBaseActorValue",
                        "ModActorValue", "SetActorValue", "DamageActorValue", "RestoreActorValue", "GetClampedActorValue"),
    "MagicTarget": ("GetActiveEffectList", "HasMagicEffect", "VisitActiveEffects", "DispelEffect", "HasEffectWithArchetype"),
    "ActorState": ("GetWeaponState", "IsWeaponDrawn", "GetAttackState", "GetSitSleepState", "GetKnockState", "GetLifeState",
                   "IsStaggered", "IsBleedingOut", "IsUnconscious", "IsReanimated", "IsSprinting", "IsSwimming"),
}
BASE_OF = {name: base for base, names in BASES.items() for name in names}
CALL = re.compile(r"(?:->|\.)\s*(" + "|".join(BASE_OF) + r")\s*\(")
COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)


def direct_calls(source: str) -> list[tuple[int, str]]:
    """기반 클래스 접근자를 거쳤다는 근거가 없는 호출의 (줄 번호, 코드)."""
    text = COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m[0]), source)
    lines, declarations, found = source.splitlines(), {}, []
    for call in CALL.finditer(text):
        base, before = BASE_OF[call[1]], text[max(0, call.start() - 200):call.start()].rstrip()
        if before.endswith(f"As{base}()"):
            continue
        receiver = re.search(r"(\w+)(?:\.get\(\))?$", before)
        if receiver:
            # 가장 가까운 앞쪽 선언을 본다. 멤버처럼 뒤에서 선언하면 그 파일의 아무 선언이나 본다.
            name = receiver[1]
            if name not in declarations:
                pattern = rf"(?:\bauto|(?<=[\w>])\s*[*&])\s*{name}\b(?=\s*(?:=(?!=)|[,);:{{]))"
                declarations[name] = [match.start() for match in re.finditer(pattern, text)]
            earlier = [at for at in declarations[name] if at < call.start()]
            for at in earlier[-1:] or declarations[name][-1:]:
                statement = text[text.rfind("\n", 0, at) + 1:text.find(";", at)]
                if base in statement:
                    break
            else:
                receiver = None
        if not receiver:
            line = text.count("\n", 0, call.start()) + 1
            found.append((line, lines[line - 1].strip()))
    return found


def test_engine_base_classes_are_reached_through_accessors():
    files = [path for path in sorted(SOURCES.rglob("*")) if path.suffix in {".cpp", ".h", ".inl"}]
    assert files
    offenders = [f"{path.relative_to(SOURCES).as_posix()}:{line}: {code}"
                 for path in files for line, code in direct_calls(path.read_text(encoding="utf-8"))]
    assert not offenders, "\n".join(offenders)


def test_checker_tells_owners_from_actors():
    good = """
        auto* av = player->AsActorValueOwner(); av->GetActorValue(x);
        player->AsActorValueOwner()->ModActorValue(m, x, 1);
        void F(RE::ActorValueOwner& values) { values.SetActorValue(x, 1); }
        if (ready && av) Use(*av, 1); av->SetActorValue(x, 0);
        // player->GetActorValue(x);
        player->GetActorValueMax(x);
    """
    assert direct_calls(good) == []
    bad = """
        void F(RE::Actor* owner) {
            owner->GetActorValue(x);
            target.get()->GetPermanentActorValue(x);
            auto* state = owner->AsActorState(); owner->IsStaggered();
        }
    """
    assert [line for line, _ in direct_calls(bad)] == [3, 4, 5]
