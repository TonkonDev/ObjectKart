bl_info = {
    "name": "ObjectKart Kart Creator",
    "author": "ObjectKart",
    "version": (1, 0, 0),
    "blender": (4, 0, 0),
    "location": "View3D > Sidebar > ObjectKart",
    "description": "Create and export ObjectKart karts",
    "category": "Object",
}

import bpy
from . import properties, operators, ui, placeholder, exporter, validation

classes = (
    properties.OKKartProperties,
    operators.OBJECTKART_OT_import_placeholder,
    operators.OBJECTKART_OT_export_kart,
    operators.OBJECTKART_OT_validate_kart,
    ui.OBJECTKART_PT_panel,
)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)
    bpy.types.Scene.ok_kart = bpy.props.PointerProperty(type=properties.OKKartProperties)


def unregister():
    del bpy.types.Scene.ok_kart
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
