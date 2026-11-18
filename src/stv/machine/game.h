// The games this board runs, by MAME 0.289's set names (the tools' --game). Ours.
#pragma once
#include <string>

namespace stv {

enum class game { vfremix, vfkids, diehard };

inline const char *game_set_name(game g)
{
	switch (g)
	{
	case game::vfremix: return "vfremix";
	case game::vfkids: return "vfkids";
	case game::diehard: return "diehard";
	}
	return "?";
}

inline bool game_from_set_name(const std::string &name, game &g)
{
	for (game k : { game::vfremix, game::vfkids, game::diehard })
		if (name == game_set_name(k)) { g = k; return true; }
	return false;
}

} // namespace stv
