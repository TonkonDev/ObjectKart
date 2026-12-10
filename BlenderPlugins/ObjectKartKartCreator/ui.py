import bpy
from bpy.types import Panel


class OBJECTKART_PT_panel(Panel):
    bl_label = "ObjectKart"
    bl_idname = "OBJECTKART_PT_panel"
    bl_space_type = 'VIEW_3D'
    bl_region_type = 'UI'
    bl_category = "ObjectKart"

    def draw(self, context):
        layout = self.layout
        props = context.scene.ok_kart

        layout.operator("objectkart.import_placeholder", text="Import Placeholder Kart")
        layout.prop(props, "kart_id")
        layout.prop(props, "display_name")
        layout.prop(props, "description")
        layout.prop(props, "visual_scale")
        layout.prop(props, "body_color")
        layout.prop(props, "accent_color")
        layout.prop(props, "character_mount")
        layout.prop(props, "collision_half_extents")
        layout.prop(props, "collision_radius")

        box = layout.box()
        box.label(text="Wheels")
        box.prop(props, "wheel_fl")
        box.prop(props, "wheel_fr")
        box.prop(props, "wheel_rl")
        box.prop(props, "wheel_rr")

        layout.prop(props, "seat_point")
        layout.prop(props, "content_pack_path")
        layout.prop(props, "export_preset")

        layout.operator("objectkart.validate_kart", text="Validate")
        layout.operator("objectkart.export_kart", text="Export Kart")
