import bpy


def _remove_existing():
    for obj in list(bpy.data.objects):
        name = obj.name
        is_old_placeholder = name.startswith("Kart_") or name.startswith("Wheel_") or name.startswith("Seat_Point")
        is_default_cube = name == "Cube" and obj.type == 'MESH' and tuple(obj.dimensions) == (2.0, 2.0, 2.0)
        if is_old_placeholder or is_default_cube:
            bpy.data.objects.remove(obj, do_unlink=True)


def _box(name, location, size):
    bpy.ops.mesh.primitive_cube_add(size=1, location=location)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return obj


def _cylinder(name, location, radius, depth, rotation):
    bpy.ops.mesh.primitive_cylinder_add(radius=radius, depth=depth, location=location, rotation=rotation)
    obj = bpy.context.active_object
    obj.name = name
    return obj


def create_placeholder():
    _remove_existing()

    # Body: one simple horizontal box (length along Blender Y, height along Z).
    body = _box("Kart_Body", (0.0, 0.0, 0.25), (1.2, 2.0, 0.4))

    # Four wheels at the corners. Cylinders are rotated so their axle is X.
    wheel_positions = [(-0.65, -0.85, 0.15), (0.65, -0.85, 0.15),
                      (-0.65, 0.85, 0.15), (0.65, 0.85, 0.15)]
    wheels = []
    for i, pos in enumerate(wheel_positions):
        w = _cylinder("Kart_Wheel_{}".format(["FL", "FR", "RL", "RR"][i]), pos, 0.22, 0.25, (0.0, 1.5708, 0.0))
        wheels.append(w)

    # Seat point on top of the body.
    bpy.ops.object.empty_add(type='PLAIN_AXES', location=(0.0, 0.0, 0.55))
    seat = bpy.context.active_object
    seat.name = "Kart_Seat_Point"

    # Cone in front to show direction.
    bpy.ops.mesh.primitive_cone_add(radius1=0.18, depth=0.45, location=(0.0, -1.15, 0.35),
                                    rotation=(1.5708, 0.0, 0.0))
    front = bpy.context.active_object
    front.name = "Kart_Front"

    return body, wheels, front, seat
