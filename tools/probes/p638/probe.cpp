// #638: monitor domain 77 with the Fast DDS Statistics Backend alone, with its warnings shown
// (each dropped RTPS_SENT sample logs one), wait, then list each participant and every DataWriter
// that has a participant's GUID (the backend's metatraffic writer), and dump the database.
// usage: probe [seconds] [dump.json]
#include <fastdds/dds/log/Log.hpp>
#include <fastdds_statistics_backend/StatisticsBackend.hpp>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <regex>
#include <set>
#include <string>
#include <thread>

using namespace eprosima::statistics_backend;
using eprosima::fastdds::dds::Log;

int main(int argc, char** argv)
{
    Log::SetVerbosity(Log::Kind::Warning);
    Log::SetCategoryFilter(std::regex("BACKEND_DATABASE_QUEUE"));
    EntityId monitor = StatisticsBackend::init_monitor(77, nullptr, CallbackMask::all(), DataKindMask::all());
    std::this_thread::sleep_for(std::chrono::seconds(argc > 1 ? std::atoi(argv[1]) : 20));
    Log::Flush();

    std::set<std::string> participant_guids;
    for (EntityId p : StatisticsBackend::get_entities(EntityKind::PARTICIPANT, monitor))
    {
        Info info = StatisticsBackend::get_info(p);
        participant_guids.insert(info["guid"].get<std::string>());
        std::cout << "participant " << p.value() << " guid " << info["guid"] << std::endl;
    }
    for (EntityId w : StatisticsBackend::get_entities(EntityKind::DATAWRITER, monitor))
    {
        Info info = StatisticsBackend::get_info(w);
        if (participant_guids.count(info["guid"].get<std::string>()))
        {
            std::cout << "datawriter " << w.value() << " name " << info["name"] << " guid " << info["guid"]
                      << std::endl;
        }
    }
    if (argc > 2)
    {
        StatisticsBackend::dump_database(argv[2], false);
    }
    StatisticsBackend::stop_monitor(monitor);
    return 0;
}
