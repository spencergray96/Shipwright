#include "../GridToolSceneData.h"

// Forward declarations for cross-file and same-file references
extern Gfx varrock_sewers_room_0_shapeHeader_entry_0_opaque[];

RoomShapeDListsEntry varrock_sewers_room_0_shapeDListsEntry[1] = {
    { varrock_sewers_room_0_shapeHeader_entry_0_opaque, NULL }
};

RoomShapeNormal varrock_sewers_room_0_shapeHeader = {
    ROOM_SHAPE_TYPE_NORMAL,
    ARRAY_COUNT(varrock_sewers_room_0_shapeDListsEntry),
    varrock_sewers_room_0_shapeDListsEntry,
    varrock_sewers_room_0_shapeDListsEntry + ARRAY_COUNT(varrock_sewers_room_0_shapeDListsEntry)
};
