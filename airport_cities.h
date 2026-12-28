#pragma once
// Compact offline IATA/ICAO -> City lookup table for Tab5 Flight Radar route expansion.
// Turns "EWR-LAX" or "KEWR -> KLAX" into "EWR->LAX · Newark->Los Angeles".
#include <cctype>
#include <cstring>
#include <string>

namespace tab5_cities {

struct AirportCity {
  const char *iata;
  const char *city;
};

// ~190 major US, Canadian, Caribbean, European, Middle East, and Asian hubs
static constexpr AirportCity AIRPORTS[] = {
    // NYC / NJ Metro & Northeast
    {"EWR", "Newark"}, {"JFK", "New York"}, {"LGA", "LaGuardia"}, {"TEB", "Teterboro"},
    {"HPN", "White Plains"}, {"ISP", "Islip"}, {"SWF", "Newburgh"}, {"MMU", "Morristown"},
    {"CDW", "Caldwell"}, {"FRG", "Farmingdale"}, {"TTN", "Trenton"}, {"ACY", "Atlantic City"},
    {"PHL", "Philadelphia"}, {"BOS", "Boston"}, {"PVD", "Providence"}, {"BDL", "Hartford"},
    {"MHT", "Manchester"}, {"PWM", "Portland ME"}, {"BTV", "Burlington"}, {"ALB", "Albany"},
    {"SYR", "Syracuse"}, {"ROC", "Rochester"}, {"BUF", "Buffalo"}, {"PIT", "Pittsburgh"},
    {"MDT", "Harrisburg"}, {"ABE", "Allentown"}, {"AVP", "Scranton"}, {"BGR", "Bangor"},
    // Mid-Atlantic & Southeast
    {"DCA", "Wash DC"}, {"IAD", "Dulles"}, {"BWI", "Baltimore"}, {"RIC", "Richmond"},
    {"ORF", "Norfolk"}, {"RDU", "Raleigh"}, {"CLT", "Charlotte"}, {"GSO", "Greensboro"},
    {"CHS", "Charleston"}, {"SAV", "Savannah"}, {"MYR", "Myrtle Bch"}, {"ATL", "Atlanta"},
    {"BHM", "Birmingham"}, {"BNA", "Nashville"}, {"MEM", "Memphis"}, {"SDF", "Louisville"},
    {"CVG", "Cincinnati"}, {"JAX", "Jacksonville"}, {"MCO", "Orlando"}, {"TPA", "Tampa"},
    {"SRQ", "Sarasota"}, {"RSW", "Ft Myers"}, {"PBI", "West Palm"}, {"FLL", "Ft Lauderdl"},
    {"MIA", "Miami"}, {"EYW", "Key West"}, {"MSY", "New Orleans"}, {"PNS", "Pensacola"},
    // Midwest
    {"ORD", "Chicago"}, {"MDW", "Chicago MDW"}, {"DTW", "Detroit"}, {"CLE", "Cleveland"},
    {"CMH", "Columbus"}, {"IND", "Indianapolis"}, {"MKE", "Milwaukee"}, {"MSP", "Minneapolis"},
    {"STL", "St Louis"}, {"MCI", "Kansas City"}, {"OMA", "Omaha"}, {"DSM", "Des Moines"},
    {"GRR", "Grand Rapids"}, {"MSN", "Madison"}, {"ICT", "Wichita"},
    // South / Texas / Mountain
    {"DFW", "Dallas"}, {"DAL", "Dallas Love"}, {"IAH", "Houston"}, {"HOU", "Houston HOB"},
    {"AUS", "Austin"}, {"SAT", "San Antonio"}, {"ELP", "El Paso"}, {"OKC", "Oklahoma City"},
    {"TUL", "Tulsa"}, {"DEN", "Denver"}, {"COS", "Colo Springs"}, {"SLC", "Salt Lake"},
    {"PHX", "Phoenix"}, {"TUS", "Tucson"}, {"ABQ", "Albuquerque"}, {"LAS", "Las Vegas"},
    {"RNO", "Reno"}, {"BOI", "Boise"}, {"BZN", "Bozeman"}, {"JAC", "Jackson Hole"},
    {"ASE", "Aspen"}, {"EGE", "Vail"}, {"HDN", "Steamboat"},
    // West Coast & Alaska / Hawaii
    {"LAX", "Los Angeles"}, {"BUR", "Burbank"}, {"SNA", "Orange Cnty"}, {"ONT", "Ontario CA"},
    {"LGB", "Long Beach"}, {"SAN", "San Diego"}, {"PSP", "Palm Springs"}, {"SFO", "San Francisco"},
    {"OAK", "Oakland"}, {"SJC", "San Jose"}, {"SMF", "Sacramento"}, {"SBA", "Santa Barbara"},
    {"PDX", "Portland"}, {"SEA", "Seattle"}, {"GEG", "Spokane"}, {"ANC", "Anchorage"},
    {"HNL", "Honolulu"}, {"OGG", "Maui"}, {"KOA", "Kona"}, {"LIH", "Kauai"},
    // Canada
    {"YYZ", "Toronto"}, {"YTZ", "Toronto City"}, {"YUL", "Montreal"}, {"YOW", "Ottawa"},
    {"YHZ", "Halifax"}, {"YQB", "Quebec City"}, {"YWG", "Winnipeg"}, {"YYC", "Calgary"},
    {"YEG", "Edmonton"}, {"YVR", "Vancouver"},
    // Caribbean / Mexico / Central & South America
    {"SJU", "San Juan"}, {"STT", "St Thomas"}, {"STX", "St Croix"}, {"BQN", "Aguadilla"},
    {"NAS", "Nassau"}, {"MBJ", "Montego Bay"}, {"KIN", "Kingston"}, {"PUJ", "Punta Cana"},
    {"SDQ", "Santo Domingo"}, {"STI", "Santiago DR"}, {"AUA", "Aruba"}, {"CUR", "Curacao"},
    {"SXM", "St Maarten"}, {"BDA", "Bermuda"}, {"PLS", "Turks&Caicos"}, {"GCM", "Grand Cayman"},
    {"BGI", "Barbados"}, {"POS", "Trinidad"}, {"UVF", "St Lucia"}, {"ANU", "Antigua"},
    {"CUN", "Cancun"}, {"MEX", "Mexico City"}, {"GDL", "Guadalajara"}, {"MTY", "Monterrey"},
    {"SJD", "Los Cabos"}, {"PVR", "Puerto Vallarta"}, {"SJO", "San Jose CR"}, {"LIR", "Liberia CR"},
    {"PTY", "Panama City"}, {"SAL", "San Salvador"}, {"GUA", "Guatemala"}, {"BOG", "Bogota"},
    {"MDE", "Medellin"}, {"LIM", "Lima"}, {"UIO", "Quito"}, {"GYE", "Guayaquil"},
    {"SCL", "Santiago"}, {"EZE", "Buenos Aires"}, {"GRU", "Sao Paulo"}, {"GIG", "Rio"},
    // Europe
    {"LHR", "London"}, {"LGW", "London LGW"}, {"STN", "London STN"}, {"MAN", "Manchester"},
    {"EDI", "Edinburgh"}, {"GLA", "Glasgow"}, {"DUB", "Dublin"}, {"SNN", "Shannon"},
    {"CDG", "Paris"}, {"ORY", "Paris Orly"}, {"NCE", "Nice"}, {"AMS", "Amsterdam"},
    {"BRU", "Brussels"}, {"FRA", "Frankfurt"}, {"MUC", "Munich"}, {"BER", "Berlin"},
    {"DUS", "Dusseldorf"}, {"HAM", "Hamburg"}, {"ZRH", "Zurich"}, {"GVA", "Geneva"},
    {"VIE", "Vienna"}, {"PRG", "Prague"}, {"WAW", "Warsaw"}, {"BUD", "Budapest"},
    {"CPH", "Copenhagen"}, {"ARN", "Stockholm"}, {"OSL", "Oslo"}, {"HEL", "Helsinki"},
    {"KEF", "Reykjavik"}, {"MAD", "Madrid"}, {"BCN", "Barcelona"}, {"AGP", "Malaga"},
    {"LIS", "Lisbon"}, {"OPO", "Porto"}, {"PDL", "Azores"}, {"FCO", "Rome"},
    {"MXP", "Milan"}, {"VCE", "Venice"}, {"NAP", "Naples"}, {"ATH", "Athens"},
    {"IST", "Istanbul"}, {"SAW", "Istanbul"},
    // Middle East / Africa
    {"TLV", "Tel Aviv"}, {"DXB", "Dubai"}, {"AUH", "Abu Dhabi"}, {"DOH", "Doha"},
    {"RUH", "Riyadh"}, {"JED", "Jeddah"}, {"AMM", "Amman"}, {"CAI", "Cairo"},
    {"CMN", "Casablanca"}, {"ADD", "Addis Ababa"}, {"JNB", "Johannesburg"}, {"CPT", "Cape Town"},
    {"LOS", "Lagos"}, {"ACC", "Accra"}, {"NBO", "Nairobi"},
    // Asia / Pacific
    {"DEL", "Delhi"}, {"BOM", "Mumbai"}, {"BLR", "Bengaluru"}, {"HYD", "Hyderabad"},
    {"MAA", "Chennai"}, {"HND", "Tokyo"}, {"NRT", "Tokyo"}, {"KIX", "Osaka"},
    {"ICN", "Seoul"}, {"TPE", "Taipei"}, {"HKG", "Hong Kong"}, {"PVG", "Shanghai"},
    {"PEK", "Beijing"}, {"CAN", "Guangzhou"}, {"SIN", "Singapore"}, {"BKK", "Bangkok"},
    {"MNL", "Manila"}, {"SYD", "Sydney"}, {"MEL", "Melbourne"}, {"AKL", "Auckland"},
};

// Map common 4-letter ICAO codes to their 3-letter IATA equivalents (US Kxxx + major intl)
static inline std::string normalize_code(const std::string &code) {
  std::string c;
  for (char ch : code) {
    if (std::isalnum((unsigned char) ch)) c.push_back((char) std::toupper((unsigned char) ch));
  }
  if (c.size() == 4) {
    if (c[0] == 'K' || c[0] == 'C') return c.substr(1);  // KEWR->EWR, CYYZ->YYZ
    if (c == "EGLL") return "LHR";
    if (c == "EGKK") return "LGW";
    if (c == "EGSS") return "STN";
    if (c == "EGCC") return "MAN";
    if (c == "EGPH") return "EDI";
    if (c == "EIDW") return "DUB";
    if (c == "EINN") return "SNN";
    if (c == "LFPG") return "CDG";
    if (c == "LFPO") return "ORY";
    if (c == "LFMN") return "NCE";
    if (c == "EHAM") return "AMS";
    if (c == "EBBR") return "BRU";
    if (c == "EDDF") return "FRA";
    if (c == "EDDM") return "MUC";
    if (c == "EDDB") return "BER";
    if (c == "LSZH") return "ZRH";
    if (c == "LSGG") return "GVA";
    if (c == "LOWW") return "VIE";
    if (c == "EKCH") return "CPH";
    if (c == "ESSA") return "ARN";
    if (c == "ENGM") return "OSL";
    if (c == "EFHK") return "HEL";
    if (c == "BIKF") return "KEF";
    if (c == "LEMD") return "MAD";
    if (c == "LEBL") return "BCN";
    if (c == "LPPT") return "LIS";
    if (c == "LPPR") return "OPO";
    if (c == "LIRF") return "FCO";
    if (c == "LIMC") return "MXP";
    if (c == "LIPZ") return "VCE";
    if (c == "LIRN") return "NAP";
    if (c == "LGAV") return "ATH";
    if (c == "LTFM") return "IST";
    if (c == "LLBG") return "TLV";
    if (c == "OMDB") return "DXB";
    if (c == "OMAA") return "AUH";
    if (c == "OTHH") return "DOH";
    if (c == "VIDP") return "DEL";
    if (c == "VABB") return "BOM";
    if (c == "VOBL") return "BLR";
    if (c == "RJTT") return "HND";
    if (c == "RJAA") return "NRT";
    if (c == "RKSI") return "ICN";
    if (c == "RCTP") return "TPE";
    if (c == "VHHH") return "HKG";
    if (c == "ZSPD") return "PVG";
    if (c == "WSSS") return "SIN";
    if (c == "TJSJ") return "SJU";
    if (c == "MMUN") return "CUN";
    if (c == "MMMX") return "MEX";
    if (c == "MYNN") return "NAS";
    if (c == "MKJS") return "MBJ";
    if (c == "MDPC") return "PUJ";
    if (c == "TNCA") return "AUA";
    if (c == "TXKF") return "BDA";
    if (c == "SBGR") return "GRU";
    if (c == "SKBO") return "BOG";
    if (c == "MPTO") return "PTY";
    if (c == "PHNL") return "HNL";
    if (c == "PANC") return "ANC";
  }
  return c;
}

static inline const char *lookup(const std::string &raw_code) {
  std::string key = normalize_code(raw_code);
  if (key.size() != 3) return nullptr;
  for (const auto &a : AIRPORTS) {
    if (key == a.iata) return a.city;
  }
  return nullptr;
}

// Expand "ROUTE  RDU - EWR - CLE" or "KEWR-KLAX" into "RDU-EWR-CLE  Raleigh-Newark-Cleveland"
static inline std::string expand_route(const std::string &raw) {
  if (raw.empty() || raw.find("...") != std::string::npos || raw.find("TAP ") != std::string::npos ||
      raw.find("DOWNLOAD") != std::string::npos || raw.find("N/A") != std::string::npos) {
    return raw;
  }
  // Strip optional leading "ROUTE" prefix used by core.yaml's sel_route_l
  std::string src = raw;
  if (src.rfind("ROUTE", 0) == 0) {
    src = src.substr(5);
  }
  // Extract tokens separated by '-', '>', '/', ' '
  std::string tokens[4];
  int n = 0;
  std::string cur;
  for (char ch : src) {
    if (std::isalnum((unsigned char) ch)) {
      cur.push_back(ch);
    } else {
      if (!cur.empty() && n < 4) tokens[n++] = cur;
      cur.clear();
    }
  }
  if (!cur.empty() && n < 4) tokens[n++] = cur;
  if (n < 2) return raw;

  bool any = false;
  std::string cities, codes;
  for (int i = 0; i < n; i++) {
    std::string norm = normalize_code(tokens[i]);
    const char *city = lookup(tokens[i]);
    if (city) any = true;
    if (i > 0) {
      cities += "-";
      codes += "-";
    }
    cities += city ? city : norm;
    codes += norm;
  }
  if (!any) return raw;
  return codes + "  " + cities;
}

}  // namespace tab5_cities
