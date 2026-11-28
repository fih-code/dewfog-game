#include "build.h"

const BlockDef BLOCKS[BLOCK_KINDS] = {
    [BLOCK_ICE]   = { "Ice block", "Water freezes into ice! 1 water makes 4 ice blocks.",
                      { [MOL_WATER] = 1 }, 4,
                      { 170, 225, 245, 255 }, {  70, 130, 170, 255 } },
    [BLOCK_STONE] = { "Stone", "Carbon dioxide in water slowly turns to rock, like limestone. 1 CO2 + 1 water makes 6 stones.",
                      { [MOL_WATER] = 1, [MOL_CO2] = 1 }, 6,
                      { 150, 150, 160, 255 }, {  80,  80,  92, 255 } },
    [BLOCK_HEDGE] = { "Hedge", "Plants grow from carbon dioxide and water, and ammonia feeds them! Makes 8 hedge blocks.",
                      { [MOL_WATER] = 1, [MOL_CO2] = 1, [MOL_AMMONIA] = 1 }, 8,
                      {  80, 170,  80, 255 }, {  35,  90,  45, 255 } },
};
