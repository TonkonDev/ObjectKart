import bpy
from bpy.types import Operator


class OBJECTKART_OT_import_placeholder(Operator):
    bl_idname = "objectkart.import_placeholder"
    bl_label = "Import Placeholder Kart"
    bl_options = {'REGISTER', 'UNDO'}

    def execute(self, context):
        from . import placeholder
        body, wheels, front, seat = placeholder.create_placeholder()
        props = context.scene.ok_kart
        if len(wheels) >= 4:
            props.wheel_fl = wheels[0]
            props.wheel_fr = wheels[1]
            props.wheel_rl = wheels[2]
            props.wheel_rr = wheels[3]
        props.seat_point = seat
        self.report({'INFO'}, "Placeholder kart created")
        return {'FINISHED'}


class OBJECTKART_OT_export_kart(Operator):
    bl_idname = "objectkart.export_kart"
    bl_label = "Export Kart"
    bl_options = {'REGISTER'}

    def execute(self, context):
        from . import exporter
        ok, msg = exporter.export_kart(context, context.scene.ok_kart)
        if ok:
            self.report({'INFO'}, msg)
            return {'FINISHED'}
        self.report({'ERROR'}, msg)
        return {'CANCELLED'}


class OBJECTKART_OT_validate_kart(Operator):
    bl_idname = "objectkart.validate_kart"
    bl_label = "Validate Kart"
    bl_options = {'REGISTER'}

    def execute(self, context):
        from . import validation
        errors = validation.validate(context.scene.ok_kart)
        if errors:
            self.report({'ERROR'}, "; ".join(errors))
            return {'CANCELLED'}
        self.report({'INFO'}, "Validation passed")
        return {'FINISHED'}
