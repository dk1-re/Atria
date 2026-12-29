// Integer pixel centres and half-open rectangles agree even at odd resolutions.
uniform int uTileSize;
#ifdef WRITE_GRID
layout(std430,binding=4) writeonly buffer DepthRanges { vec2 intervals[]; };
#else
layout(std430,binding=4) readonly buffer DepthRanges { vec2 intervals[]; };
#endif
ivec2 tileGrid() {
    if(uTileSize==0)return ivec2(grid.xy);
    return (ivec2(uViewport)+uTileSize-1)/uTileSize;
}
ivec2 tileAt(ivec2 p) {
    if(uTileSize==0)return ((2*p+1)*ivec2(grid.xy))/(2*ivec2(uViewport));
    return p/uTileSize;
}
ivec2 tileBegin(ivec2 tile) {
    if(uTileSize==0) {
        ivec2 g=ivec2(grid.xy);
        return (tile*2*ivec2(uViewport)+g-1)/(2*g);
    }
    return min(tile*uTileSize,ivec2(uViewport));
}
