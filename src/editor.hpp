#pragma once
#include "types.hpp"

class LevelEditorLayer;
namespace hydrogen::editor {
// Called exclusively via Session's queued main-thread bridge.
void check(LevelEditorLayer*);
std::string identity(LevelEditorLayer*);
Layout scan(LevelEditorLayer*);
std::vector<int> allocateGroups(LevelEditorLayer*, size_t count);
std::string apply(LevelEditorLayer*, Edit const&, std::string const& fingerprint);
Pixels capture(LevelEditorLayer*, Frame const&, std::string const& fingerprint);
}
