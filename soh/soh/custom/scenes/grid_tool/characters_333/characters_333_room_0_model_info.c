#include "../GridToolSceneData.h"

// Forward declarations for cross-file and same-file references
extern Gfx characters_333_room_0_shapeHeader_entry_0_opaque[];

RoomShapeDListsEntry characters_333_room_0_shapeDListsEntry[1] = {
    { characters_333_room_0_shapeHeader_entry_0_opaque, NULL }
};

RoomShapeNormal characters_333_room_0_shapeHeader = {
    ROOM_SHAPE_TYPE_NORMAL,
    ARRAY_COUNT(characters_333_room_0_shapeDListsEntry),
    characters_333_room_0_shapeDListsEntry,
    characters_333_room_0_shapeDListsEntry + ARRAY_COUNT(characters_333_room_0_shapeDListsEntry)
};
