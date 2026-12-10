import bpy
import os


def validate(props):
    errors = []
    if not props.kart_id.strip():
        errors.append("Kart ID is required.")
    if not props.content_pack_path or not os.path.isdir(props.content_pack_path):
        errors.append("Choose a valid content pack folder.")
    if props.wheel_fl is None:
        errors.append("Assign Wheel FL.")
    if props.wheel_fr is None:
        errors.append("Assign Wheel FR.")
    if props.wheel_rl is None:
        errors.append("Assign Wheel RL.")
    if props.wheel_rr is None:
        errors.append("Assign Wheel RR.")
    if props.seat_point is None:
        errors.append("Assign Seat Point.")
    return errors
