// How many meters of a surface that faces the camera one pixel covers, height being the pixels of the picture.
float pixelSize(mat4 projection, float depth, float height) {
    float reach = projection[3][3] == 1.0 ? 1.0 : depth;
    return 2.0 * reach / (abs(projection[1][1]) * height);
}
