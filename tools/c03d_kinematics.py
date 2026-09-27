"""轮速单位与差速运动学；不依赖 ROS，可在 ROS 节点回调中复用。"""
import math

WHEEL_DIAMETER_M = 0.065
WHEEL_CIRCUMFERENCE_M = math.pi * WHEEL_DIAMETER_M


def _finite(value):
    value = float(value)
    if not math.isfinite(value):
        raise ValueError("kinematics requires finite values")
    return value


def rpm_to_mps(rpm):
    return _finite(_finite(rpm) * (WHEEL_CIRCUMFERENCE_M / 60.0))


def mps_to_rpm(mps):
    return _finite(_finite(mps) * (60.0 / WHEEL_CIRCUMFERENCE_M))


def twist_to_wheel_mps(linear_mps, angular_rad_s, track_width_m):
    """返回(左轮,右轮)m/s；正角速度向左转，轮距为两轮接地点中心间距。"""
    width = _finite(track_width_m)
    if width <= 0:
        raise ValueError("track_width_m must be positive; measure your chassis")
    v, w = _finite(linear_mps), _finite(angular_rad_s)
    half_difference = w * (width / 2.0)
    return _finite(v - half_difference), _finite(v + half_difference)
