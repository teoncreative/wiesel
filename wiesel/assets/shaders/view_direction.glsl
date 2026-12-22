// Direction from a surface point toward the eye. An orthographic camera sees
// every point along the same direction, so its position says nothing here.
// TOCHECK: not run on a GPU. With an orthographic camera, highlights should
// hold still while the camera pans.
vec3 viewDirection(mat4 view, mat4 projection, vec3 eye, vec3 worldPos) {
    if (projection[3][3] == 1.0) {
        // The world axis the camera looks along is the third row of its view.
        return -normalize(vec3(view[0][2], view[1][2], view[2][2]));
    }
    return normalize(eye - worldPos);
}
