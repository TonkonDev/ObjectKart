import bpy
from bpy.props import (StringProperty, FloatProperty, FloatVectorProperty,
                       PointerProperty, EnumProperty, BoolProperty)
from bpy.types import PropertyGroup


class OKKartProperties(PropertyGroup):
    kart_id: StringProperty(name="Kart ID", default="my_kart")
    display_name: StringProperty(name="Display Name", default="MY KART")
    description: StringProperty(name="Description", default="")
    visual_scale: FloatProperty(name="Visual Scale", default=1.0, min=0.1)
    body_color: FloatVectorProperty(name="Body Color", subtype='COLOR', size=4, default=(0.85, 0.25, 0.2, 1.0))
    accent_color: FloatVectorProperty(name="Accent Color", subtype='COLOR', size=4, default=(0.2, 0.2, 0.22, 1.0))
    character_mount: FloatVectorProperty(name="Character Mount", size=3, default=(0.0, 0.52, 0.05))
    collision_half_extents: FloatVectorProperty(name="Collision Half Extents", size=3, default=(0.8, 0.5, 1.25))
    collision_radius: FloatProperty(name="Collision Radius", default=1.1, min=0.2)
    wheel_fl: PointerProperty(name="Wheel FL", type=bpy.types.Object)
    wheel_fr: PointerProperty(name="Wheel FR", type=bpy.types.Object)
    wheel_rl: PointerProperty(name="Wheel RL", type=bpy.types.Object)
    wheel_rr: PointerProperty(name="Wheel RR", type=bpy.types.Object)
    seat_point: PointerProperty(name="Seat Point", type=bpy.types.Object)
    content_pack_path: StringProperty(name="Content Pack Folder", subtype='DIR_PATH', default="")
    export_preset: EnumProperty(name="Export Preset", items=[
        ("default", "Default", ""),
        ("high", "High Quality", ""),
    ], default="default")
    max_speed: FloatProperty(name="Max Speed", default=27.0)
    acceleration: FloatProperty(name="Acceleration", default=20.0)
    # physics extras stored as needed
