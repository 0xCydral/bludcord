// Calls: the connection to a voice server, for a channel or for a stream.
#pragma once
#include <string>

struct Json;

namespace calls {

void join(const Json& c);
void hang(const std::string& id);
void look(const Json& c);
void share(const Json& c, bool screen);
// Leaves all of them and waits a moment for the goodbyes to go out.
void leave_all();

} // namespace calls
