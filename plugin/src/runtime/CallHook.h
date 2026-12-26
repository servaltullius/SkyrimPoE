#pragma once

#include "runtime/Addresses.h"

#include <atomic>
#include <cstdint>
#include <cstring>

// 엔진의 호출 명령(E8) 자리를 확인하고 갈아 끼운다.
namespace SkyrimPoE::Runtime::CallHook
{
    inline bool ContainsAddress(const REL::Segment& seg, std::uintptr_t addr, std::size_t size) noexcept
    {
        const auto begin = seg.address();
        const auto end = begin + seg.size();
        return addr >= begin && addr <= end && size <= (end - addr);
    }

    inline bool ReadRel32Target(std::uintptr_t site, std::uintptr_t expectedTarget, std::uintptr_t& outTarget) noexcept
    {
        const auto textSeg = REL::Module::get().segment(REL::Segment::textx);
        if (!ContainsAddress(textSeg, site, 5)) {
            return false;
        }
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(site);
        if (bytes[0] != 0xE8) {
            return false;
        }
        std::int32_t rel32 = 0;
        std::memcpy(&rel32, bytes + 1, sizeof(rel32));
        outTarget = static_cast<std::uintptr_t>(
            static_cast<std::intptr_t>(site + 5) + static_cast<std::intptr_t>(rel32));
        // C-14: 대상이 엔진 .text 내부이면 기대한 AE ID 주소와 정확히 일치하는지 대조한다.
        // (.text 밖이면 타 SKSE 모드의 트램펄린 체인으로 간주하고 연쇄 훅을 허용한다.)
        if (expectedTarget != 0 && ContainsAddress(textSeg, outTarget, 1) && outTarget != expectedTarget) {
            return false;
        }
        return true;
    }

    inline bool WasRel32CallInstalled(std::uintptr_t site, std::uintptr_t previous) noexcept
    {
        std::uintptr_t current = 0;
        return previous != 0 && ReadRel32Target(site, 0, current) && current != previous;
    }

    // 확인한 AE 1.6.1170에서만 설치한다. 다른 자리면 건드리지 않고 거짓을 돌려준다.
    template <class F>
    bool Install(const Addresses::CallSiteSpec& spec, std::uint64_t targetId, std::atomic<F>& original, F hook)
    {
        if (!Addresses::IsVerifiedRuntime(REL::Module::get().version())) return false;
        const auto site = REL::ID(spec.id).address() + spec.offset;
        auto& trampoline = SKSE::GetTrampoline();
        std::uintptr_t target = 0;
        if (!ReadRel32Target(site, REL::ID(targetId).address(), target) || trampoline.free_size() < 14) {
            SKSE::log::warn("CallHook: '{}' (ID {}+0x{:X}) not hooked.", spec.name, spec.id, spec.offset);
            return false;
        }
        original.store(reinterpret_cast<F>(target), std::memory_order_release);
        const auto previous = trampoline.write_call<5>(site, hook);
        original.store(reinterpret_cast<F>(previous), std::memory_order_release);
        return WasRel32CallInstalled(site, previous);
    }
}
