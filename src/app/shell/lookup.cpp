// SPDX-License-Identifier: MIT
// Commands that look something up: /country, /dns, /userlist, /debug.
#include <algorithm>
#include <set>

#include "../../net/socket.hpp"
#include "shell.hpp"

namespace nx::app {
namespace {

using client::Tab, client::next_word;

// two letters and the name: tzdata's iso3166.tab, which is in the public domain
constexpr std::string_view countries =
    "ADAndorra\n"
    "AEUnited Arab Emirates\n"
    "AFAfghanistan\n"
    "AGAntigua & Barbuda\n"
    "AIAnguilla\n"
    "ALAlbania\n"
    "AMArmenia\n"
    "AOAngola\n"
    "AQAntarctica\n"
    "ARArgentina\n"
    "ASSamoa (American)\n"
    "ATAustria\n"
    "AUAustralia\n"
    "AWAruba\n"
    "AXÅland Islands\n"
    "AZAzerbaijan\n"
    "BABosnia & Herzegovina\n"
    "BBBarbados\n"
    "BDBangladesh\n"
    "BEBelgium\n"
    "BFBurkina Faso\n"
    "BGBulgaria\n"
    "BHBahrain\n"
    "BIBurundi\n"
    "BJBenin\n"
    "BLSt Barthelemy\n"
    "BMBermuda\n"
    "BNBrunei\n"
    "BOBolivia\n"
    "BQCaribbean NL\n"
    "BRBrazil\n"
    "BSBahamas\n"
    "BTBhutan\n"
    "BVBouvet Island\n"
    "BWBotswana\n"
    "BYBelarus\n"
    "BZBelize\n"
    "CACanada\n"
    "CCCocos (Keeling) Islands\n"
    "CDCongo (Dem. Rep.)\n"
    "CFCentral African Rep.\n"
    "CGCongo (Rep.)\n"
    "CHSwitzerland\n"
    "CICôte d’Ivoire\n"
    "CKCook Islands\n"
    "CLChile\n"
    "CMCameroon\n"
    "CNChina\n"
    "COColombia\n"
    "CRCosta Rica\n"
    "CUCuba\n"
    "CVCape Verde\n"
    "CWCuraçao\n"
    "CXChristmas Island\n"
    "CYCyprus\n"
    "CZCzech Republic\n"
    "DEGermany\n"
    "DJDjibouti\n"
    "DKDenmark\n"
    "DMDominica\n"
    "DODominican Republic\n"
    "DZAlgeria\n"
    "ECEcuador\n"
    "EEEstonia\n"
    "EGEgypt\n"
    "EHWestern Sahara\n"
    "EREritrea\n"
    "ESSpain\n"
    "ETEthiopia\n"
    "FIFinland\n"
    "FJFiji\n"
    "FKFalkland Islands\n"
    "FMMicronesia\n"
    "FOFaroe Islands\n"
    "FRFrance\n"
    "GAGabon\n"
    "GBBritain (UK)\n"
    "GDGrenada\n"
    "GEGeorgia\n"
    "GFFrench Guiana\n"
    "GGGuernsey\n"
    "GHGhana\n"
    "GIGibraltar\n"
    "GLGreenland\n"
    "GMGambia\n"
    "GNGuinea\n"
    "GPGuadeloupe\n"
    "GQEquatorial Guinea\n"
    "GRGreece\n"
    "GSSouth Georgia & the South Sandwich Islands\n"
    "GTGuatemala\n"
    "GUGuam\n"
    "GWGuinea-Bissau\n"
    "GYGuyana\n"
    "HKHong Kong\n"
    "HMHeard Island & McDonald Islands\n"
    "HNHonduras\n"
    "HRCroatia\n"
    "HTHaiti\n"
    "HUHungary\n"
    "IDIndonesia\n"
    "IEIreland\n"
    "ILIsrael\n"
    "IMIsle of Man\n"
    "INIndia\n"
    "IOBritish Indian Ocean Territory\n"
    "IQIraq\n"
    "IRIran\n"
    "ISIceland\n"
    "ITItaly\n"
    "JEJersey\n"
    "JMJamaica\n"
    "JOJordan\n"
    "JPJapan\n"
    "KEKenya\n"
    "KGKyrgyzstan\n"
    "KHCambodia\n"
    "KIKiribati\n"
    "KMComoros\n"
    "KNSt Kitts & Nevis\n"
    "KPKorea (North)\n"
    "KRKorea (South)\n"
    "KWKuwait\n"
    "KYCayman Islands\n"
    "KZKazakhstan\n"
    "LALaos\n"
    "LBLebanon\n"
    "LCSt Lucia\n"
    "LILiechtenstein\n"
    "LKSri Lanka\n"
    "LRLiberia\n"
    "LSLesotho\n"
    "LTLithuania\n"
    "LULuxembourg\n"
    "LVLatvia\n"
    "LYLibya\n"
    "MAMorocco\n"
    "MCMonaco\n"
    "MDMoldova\n"
    "MEMontenegro\n"
    "MFSt Martin (French)\n"
    "MGMadagascar\n"
    "MHMarshall Islands\n"
    "MKNorth Macedonia\n"
    "MLMali\n"
    "MMMyanmar (Burma)\n"
    "MNMongolia\n"
    "MOMacau\n"
    "MPNorthern Mariana Islands\n"
    "MQMartinique\n"
    "MRMauritania\n"
    "MSMontserrat\n"
    "MTMalta\n"
    "MUMauritius\n"
    "MVMaldives\n"
    "MWMalawi\n"
    "MXMexico\n"
    "MYMalaysia\n"
    "MZMozambique\n"
    "NANamibia\n"
    "NCNew Caledonia\n"
    "NENiger\n"
    "NFNorfolk Island\n"
    "NGNigeria\n"
    "NINicaragua\n"
    "NLNetherlands\n"
    "NONorway\n"
    "NPNepal\n"
    "NRNauru\n"
    "NUNiue\n"
    "NZNew Zealand\n"
    "OMOman\n"
    "PAPanama\n"
    "PEPeru\n"
    "PFFrench Polynesia\n"
    "PGPapua New Guinea\n"
    "PHPhilippines\n"
    "PKPakistan\n"
    "PLPoland\n"
    "PMSt Pierre & Miquelon\n"
    "PNPitcairn\n"
    "PRPuerto Rico\n"
    "PSPalestine\n"
    "PTPortugal\n"
    "PWPalau\n"
    "PYParaguay\n"
    "QAQatar\n"
    "RERéunion\n"
    "RORomania\n"
    "RSSerbia\n"
    "RURussia\n"
    "RWRwanda\n"
    "SASaudi Arabia\n"
    "SBSolomon Islands\n"
    "SCSeychelles\n"
    "SDSudan\n"
    "SESweden\n"
    "SGSingapore\n"
    "SHSt Helena\n"
    "SISlovenia\n"
    "SJSvalbard & Jan Mayen\n"
    "SKSlovakia\n"
    "SLSierra Leone\n"
    "SMSan Marino\n"
    "SNSenegal\n"
    "SOSomalia\n"
    "SRSuriname\n"
    "SSSouth Sudan\n"
    "STSao Tome & Principe\n"
    "SVEl Salvador\n"
    "SXSt Maarten (Dutch)\n"
    "SYSyria\n"
    "SZEswatini (Swaziland)\n"
    "TCTurks & Caicos Is\n"
    "TDChad\n"
    "TFFrench S. Terr.\n"
    "TGTogo\n"
    "THThailand\n"
    "TJTajikistan\n"
    "TKTokelau\n"
    "TLEast Timor\n"
    "TMTurkmenistan\n"
    "TNTunisia\n"
    "TOTonga\n"
    "TRTurkey\n"
    "TTTrinidad & Tobago\n"
    "TVTuvalu\n"
    "TWTaiwan\n"
    "TZTanzania\n"
    "UAUkraine\n"
    "UGUganda\n"
    "UMUS minor outlying islands\n"
    "USUnited States\n"
    "UYUruguay\n"
    "UZUzbekistan\n"
    "VAVatican City\n"
    "VCSt Vincent\n"
    "VEVenezuela\n"
    "VGVirgin Islands (UK)\n"
    "VIVirgin Islands (US)\n"
    "VNVietnam\n"
    "VUVanuatu\n"
    "WFWallis & Futuna\n"
    "WSSamoa (western)\n"
    "YEYemen\n"
    "YTMayotte\n"
    "ZASouth Africa\n"
    "ZMZambia\n"
    "ZWZimbabwe\n";

void country(Tab tab, std::string_view args) {
    auto what = next_word(args);
    const bool search = what == "-s";
    if (search) what = next_word(args);
    if (what.empty()) return star(tab, "Usage: /country [-s] <code|wildcard>");
    while (what.starts_with('.')) what.remove_prefix(1);
    int found = 0;
    for (auto rest = countries; !rest.empty();) {
        const auto line = client::next_item(rest, '\n');
        const auto code = line.substr(0, 2), name = line.substr(2);
        const auto is = [&](std::string_view s) { return client::mask_matches(what, s, irc::CaseMapping::ascii); };
        if (!is(code) && !(search && is(name))) continue;
        star(tab, std::string{code} + " is " + std::string{name});
        ++found;
    }
    if (!found) star(tab, "No country has that code: " + std::string{what});
}

/// A nick's host, a name's addresses, or an address's name. Not on this thread.
void dns(Tab tab, std::string_view args) {
    const auto word = next_word(args);
    if (word.empty()) return star(tab, "Usage: /dns <nick|host|ip>");
    std::string host{word};
    if (const auto* net = shell().network(tab.net))
        if (const auto* p = net->person(word); p && !p->host.empty()) host = p->host;
    star(tab, "Looking up " + host + "\xe2\x80\xa6");
    shell().ask(Core::Work{[tab, host]() -> std::function<void()> {
        std::string answer;
        const auto found = net::look_up(host, 0);
        if (!found) answer = "Can't find " + host + ": " + found.error();
        else {
            std::set<std::string> all;
            for (const auto& a : *found) all.insert(a.text());
            char name[NI_MAXHOST];
            // it was an address: what's its name?
            if (all.contains(host) && ::getnameinfo(reinterpret_cast<const sockaddr*>(&found->front().storage), found->front().length, name, sizeof name, nullptr, 0, NI_NAMEREQD) == 0) all = {name};
            for (const auto& a : all) answer += (answer.empty() ? host + " is " : ", ") + a;
        }
        return [tab, answer] { if (shell().tabs.contains(tab)) star(tab, answer); };
    }});
}

void userlist(Tab tab) {
    const auto* net = shell().network(tab.net);
    const auto* b = shell().buffer(tab);
    const auto it = shell().tabs.find(tab);
    if (!net || !b || it == shell().tabs.end() || it->second.users.empty()) return star(tab, "There's nobody in this tab's user list");
    for (const auto& u : std::vector{it->second.users}) {
        const auto* p = net->person(u.nick);
        std::string line = std::string{u.prefix && u.prefix != ' ' ? std::string{u.prefix} : ""} + u.nick;
        if (p && !p->host.empty()) line += " (" + p->user + "@" + p->host + ")";
        if (p && p->away) line += ", away";
        client::Time last{};
        for (const auto& r : b->recent)
            if (net->support().same(r.nick, u.nick)) last = r.when;
        if (last != client::Time{}) line += ", last spoke " + date(last);
        star(tab, line);
    }
}

void debug(Tab tab) {
    const auto& s = shell();
    for (const auto& [id, net] : s.nets) star(tab, "network " + std::to_string(std::to_underlying(id)) + ": " + net.name + (s.network(id) && s.network(id)->online() ? ", online" : ", offline"));
    for (const auto& [t, shown] : std::map{s.tabs})
        star(tab, "tab " + std::to_string(std::to_underlying(t.net)) + "/" + std::to_string(std::to_underlying(t.buffer)) + ": " + shown.name + ", " + std::to_string(shown.users.size()) + " people");
}

}  // namespace

bool look_up_command(const Core::Command& c) {
    if (c.name == "country") country(c.tab, c.args);
    else if (c.name == "dns") dns(c.tab, c.args);
    else if (c.name == "userlist") userlist(c.tab);
    else if (c.name == "debug") debug(c.tab);
    else return false;
    return true;
}

}  // namespace nx::app
