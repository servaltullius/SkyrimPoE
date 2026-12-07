#include "PCH.h"
#include "runtime/TooltipProbe.h"
#include "runtime/UiHost.h"

namespace SkyrimPoE::Runtime::TooltipProbe
{
    using json = nlohmann::json;
    namespace
    {
        json lastIdentity;
        Sample lastLogged;

        json Identity(const Sample& sample)
        {
            auto data = sample.data;
            data.erase("frame");
            data.erase("thread");
            data.erase("mainThread");
            if (data.contains("marker")) {
                // Preserve a loss or a failed write once, without re-logging the same recovered row.
                data["marker"].erase("written");
                data["marker"].erase("before");
            }
            if (data.contains("cursor")) {
                const bool over = data["cursor"].is_object() && data["cursor"].value("overRow", false);
                data["cursor"] = over;
            }
            for (const auto* kind : { "cardCandidates", "listCandidates", "rowCandidates" }) {
                if (!data.contains(kind)) continue;
                for (auto& candidate : data[kind]) {
                    for (const auto* field : { "root", "local", "localToScreen", "screen", "pixels" }) candidate.erase(field);
                    if (candidate.contains("parents")) {
                        for (auto& parent : candidate["parents"]) parent.erase("_alpha");
                    }
                }
            }
            return data;
        }

    }

    void LogChanged(const Sample& sample, bool freshMenu)
    {
        const auto identity = Identity(sample);
        const bool markerLost = sample.data.contains("marker") &&
            sample.data["marker"]["before"] != sample.data["marker"]["after"];
        bool moved = false;
        for (std::size_t i = 0; i < sample.rectangles.size(); ++i) {
            moved |= Core::TooltipProbe::Moved(sample.rectangles[i], lastLogged.rectangles[i]);
        }
        if (freshMenu || identity != lastIdentity || moved || markerLost) {
            Record(sample.data);
            lastIdentity = identity;
            lastLogged = sample;
        }
    }

    json Drawing(const Sample& sample, std::uint32_t readyPage, std::uint32_t seenDomEpoch,
        const json& measurement, const json& uiScale)
    {
        static constexpr std::array kRectNames{ "card", "list", "row" };
        auto rectangles = json::object();
        for (std::size_t i = 0; i < sample.rectangles.size(); ++i) {
            if (const auto& rect = sample.rectangles[i]) rectangles[kRectNames[i]] = { rect->left, rect->top, rect->right, rect->bottom };
        }
        const auto& data = sample.data;
        const auto& row = data.at("row");
        auto uids = json::array();
        auto keys = json::array();
        for (const auto& extra : row.at("extras")) {
            if (extra.at("uid") == 0) continue;
            uids.push_back(extra.at("uid"));
            const auto& key = extra.at("key");
            const auto& ledger = extra.at("ledger");
            auto summary = std::format("{}/{} baseID={}", key.at("owner").dump(), key.at("uid").dump(), extra.at("baseID").dump());
            if (const auto& item = ledger.at("itemTracker"); !item.is_null()) {
                for (const auto& affix : item.at("affixes")) {
                    summary += std::format(" {}{}", affix.at("id").get<std::string>(), affix.at("values").dump());
                }
            }
            if (const auto& gem = ledger.at("gemInventory"); !gem.is_null()) {
                summary += std::format(" {} Lv{} S{}", gem.at("id").get<std::string>(), gem.at("level").dump(), gem.at("socketCount").dump());
            }
            keys.push_back(std::move(summary));
        }
        const auto& cursor = data.at("cursor");
        const auto input = data.at("isMouseDrivenNav") == true ? "마우스" :
            data.at("isMouseDrivenNav") == false ? "키보드·패드" : "미확인";
        const auto& marker = data.at("marker");
        const auto markerText = marker["after"].is_null() ? "없음" : marker["match"] == true ? "일치" : "불일치";
        return json{ { "page", readyPage }, { "menu", data.at("menu") }, { "index", data.at("selectedIndex") },
            { "name", row.at("name") }, { "owner", row.at("owner").at("form") }, { "holder", row.at("holder") },
            { "uids", uids }, { "keys", keys },
            { "input", input }, { "marker", markerText }, { "view", UiHost::ViewIdForLog(UiHost::View::Tooltip) },
            { "dom", seenDomEpoch }, { "shown", true }, { "reply", measurement.is_object() ? measurement.at("id").at("content") : json() },
            { "rttMs", measurement.is_object() ? measurement.at("rttMs") : json() },
            { "rectangles", rectangles }, { "cursor", cursor.contains("pixels") ? cursor.at("pixels") : json() }, { "uiScale", uiScale } };
    }
}
