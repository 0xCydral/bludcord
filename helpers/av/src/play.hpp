// Plays videos and sounds from the web.
#pragma once
#include <string>

struct Json;

namespace players {

void play(const Json& c);
void hold(const std::string& id, bool on);
void seek(const std::string& id, double to);
void loud(const std::string& id, double to);
void stop(const std::string& id);
void stop_all();
void sound(const std::string& url, double gain);

} // namespace players
