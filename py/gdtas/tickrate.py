"""The physics tick rate on the Python side: steps of the game's physics in one second.

Every conversion between seconds and ticks in py/ goes through this (dp's is
dp/src/dp/tickrate.hpp, the mod's src/mod/tickrate.hpp). Changing the number does
not adapt anything held per tick; the project is verified at 240 only, and with
any other value the results are the responsibility of whoever sets it.
"""

TICKS_PER_SECOND = 240
