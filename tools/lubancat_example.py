"""鲁班猫/PC接口示例。无参数仅离线监看，不打开真实串口。Python 3.10+。"""
import argparse
import math
import time
import c03d_host as h


def motion(client, args):
    """单线程20ms续期；首次等ACK后再判断到位。异常/退出由外层finally停车。"""
    action = args.action
    if action == 'heading':
        client.require_heading()
    client.arm()
    if action == 'heading':
        client.set_heading(1, args.a, args.max_rpm, not args.absolute)
        send = lambda: client.send_heading(1, args.a, args.max_rpm, not args.absolute)
    elif action == 'distance':
        client.set_distance(1, args.a, args.b, args.max_rpm)
        send = lambda: client.send_distance(1, args.a, args.b, args.max_rpm)
    elif action == 'pwm':
        client.set_pwm(args.a, args.b)
        send = lambda: client.send_pwm(args.a, args.b)
    elif action == 'speed':
        client.set_speed(args.a, args.b)
        send = lambda: client.send_speed(args.a, args.b)
    elif action == 'mps':
        client.set_speed_mps(args.a, args.b)
        send = lambda: client.send_speed_mps(args.a, args.b)
    else:  # ROS linear.x / angular.z；A左、D右。
        send = lambda: client.send_twist(args.a, args.b, track_width_m=.175, a_is_left=True)
        send()
    end = time.monotonic()+args.seconds
    next_print = 0
    while time.monotonic() < end:
        start = time.monotonic()
        client.poll()
        packet = client.latest
        if not client.armed:
            raise RuntimeError('控制已撤销：检查时效、传感器状态和ACK')
        if (action == 'heading' and packet.heading_done) or (action == 'distance' and packet.position_done):
            print('任务已到位；随后STOP释放会话')
            return
        send()  # 新seq、新deadline，同task和参数；不重复RUN。
        if start >= next_print:
            h.print_packet(packet)
            next_print = start+.2
        time.sleep(max(0, .02-(time.monotonic()-start)))
    if action in ('heading','distance'):
        raise TimeoutError('到位前超过主机任务时限')


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port', help='COM19或/dev/ttyUSB0；不填使用离线模拟器')
    p.add_argument('--baud', type=int, choices=(115200,921600), default=921600)
    p.add_argument('--action', choices=('monitor','hello','status','stop','speed','mps','twist',
                                       'pwm','distance','heading','servo','buzzer','pi','heading-gains'), default='monitor')
    p.add_argument('--a', type=float, default=0)
    p.add_argument('--b', type=float, default=0)
    p.add_argument('--seconds', type=float, default=5)
    p.add_argument('--max-rpm', type=float, default=40)
    p.add_argument('--absolute', action='store_true', help='航向相对于开机零点；默认相对转角')
    p.add_argument('--servo-id', type=int, choices=(1,2), default=1)
    p.add_argument('--servo-action', type=int, choices=range(4), default=0)
    p.add_argument('--ms', type=int, default=500, help='蜂鸣0关闭，1..10000定时鸣叫')
    args = p.parse_args(argv)
    if not math.isfinite(args.seconds) or not 0 < args.seconds <= 30:
        p.error('--seconds须在(0,30]秒')
    # 在RUN前完成所有运动参数验证。
    wire = dict(speed=2,pwm=7,distance=9,heading=11)
    if args.action in wire:
        extra = dict(task_id=1,max_rpm=args.max_rpm) if args.action in ('heading','distance') else {}
        if args.action=='heading':extra['relative']=not args.absolute
        h.build_command(wire[args.action],1,args.a,args.b,session=1,deadline=1,**extra)
    elif args.action=='mps':
        h.build_command(2,1,h.mps_to_rpm(args.a),h.mps_to_rpm(args.b),session=1,deadline=1)
    elif args.action=='twist':
        h.twist_to_wheel_mps(args.a,args.b,.175)
    if args.port:
        import serial
        transport = serial.Serial(args.port,args.baud,timeout=0,write_timeout=.1)
    else:
        from c03d_console import DemoSerial
        print('离线模拟器：不会连接硬件。')
        transport = DemoSerial()
    client = h.C30DClient(transport)
    try:
        if args.action=='monitor':
            end = time.monotonic()+args.seconds
            while time.monotonic()<end:
                for packet in client.poll():h.print_packet(packet)
                time.sleep(.02)
        elif args.action in ('hello','status','stop'):
            h.print_packet(client.request({'hello':1,'status':5,'stop':3}[args.action]))
        elif args.action=='servo':h.print_packet(client.set_servo(args.servo_id,args.servo_action,args.a))
        elif args.action=='buzzer':h.print_packet(client.set_buzzer(args.ms))
        elif args.action=='heading-gains':h.print_packet(client.set_heading_gains(args.a,args.b))
        elif args.action=='pi':
            h.build_command(6,1,args.a,args.b,session=1,deadline=1)
            client.open_session();h.print_packet(client.request(6,args.a,args.b))
        else:motion(client,args)
        return 0
    finally:
        if client.may_control:client.stop_best_effort()
        transport.close()

if __name__=='__main__':
    try:raise SystemExit(main())
    except KeyboardInterrupt:raise SystemExit(130)
