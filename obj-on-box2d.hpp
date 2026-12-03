/* Given an .obj object, create a 2D world.
 * The world must be pre-trianglealized, which is luckily all editors support.
 * Triangles not sitting on the horizontal plain are ignored,
 *  because not all editors support 2D exports.
 */
void CreateGeometries(b2WorldId& world, tinyobj::OptResult& obj) {
    const float size_multiplier = 4.0f;

    for (const auto & shape : obj.shapes) {
        if (shape.index_count % 3 != 0) {
            printf("These ain't triangles, but I may write my new book about you.\n");
            continue;
        }

        struct {
            float x;
            float y;
            float z;
        } p[3];

        for (size_t i = 0; i < shape.index_count; i += 3) {
            for (size_t h = 0; h < 3; ++h) {
                const auto & index = obj.attrib.indices[shape.index_offset + i + h];
                const size_t k = 3 * index.vertex_index;

                p[h].x = obj.attrib.vertices[k + 0];
                p[h].y = obj.attrib.vertices[k + 1];
                p[h].z = obj.attrib.vertices[k + 2];
            }

            if (p[0].z != 0
            ||  p[1].z != 0
            ||  p[2].z != 0) {
                continue;
            }

            box2d_easy_triangle(
                world,
                {
                    p[0].x * size_multiplier,
                    p[0].y * size_multiplier,
                },
                {
                    p[1].x * size_multiplier,
                    p[1].y * size_multiplier,
                },
                {
                    p[2].x * size_multiplier,
                    p[2].y * size_multiplier,
                }
            );
        }
    }
}
