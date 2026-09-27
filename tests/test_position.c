#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include "position_loop.h"
#include "motor_config.h"

int main(void)
{
    PositionLoop p;
    assert(!PositionLoop_Begin(&p,0,0,1,60));
    assert(!PositionLoop_Begin(&p,INT32_MAX,832,1,60));
    assert(!PositionLoop_Begin(&p,INT32_MAX-10,832,1,60));
    assert(!PositionLoop_ValidRequest(NAN,0,60));
    assert(!PositionLoop_ValidRequest(21,0,60));
    assert(!PositionLoop_ValidRequest(1,0,0));
    assert(!PositionLoop_ValidRequest(1,0,301));
    assert(PositionLoop_Begin(&p,1000000000,832,0.1f,60));
    assert(PositionLoop_Update(&p,1000000000,0)>0);
    assert(PositionLoop_Update(&p,1000000000+200,10)>0);
    assert(PositionLoop_Update(&p,1000000000+500,10)<0); /* 越过目标，反向纠偏 */
    for(unsigned i=0;i<30;i++) { assert(PositionLoop_Update(&p,1000000000+407,10)==0); }
    assert(!p.done); /* 到位但仍运动，不得报告完成 */
    for(unsigned i=0;i<19;i++) { assert(PositionLoop_Update(&p,1000000000+407,0)==0); }
    assert(!p.done);PositionLoop_Update(&p,1000000000+407,0);assert(p.done);
    assert(PositionLoop_Update(&p,1000000000,0)==0); /* 完成锁存，不主动驻车 */
    assert(isnan(PositionLoop_Update(&p,INT32_MAX,0)));
    assert(PositionLoop_Begin(&p,0,832,-1,20));
    assert(PositionLoop_Update(&p,0,0)==-20);
    assert(PositionLoop_Begin(&p,0,832,0,60));
    assert(PositionLoop_Update(&p,100,30)==0); /* 零距离轮不纠偏、不驱动 */
    for(unsigned i=0;i<20;i++)assert(PositionLoop_Update(&p,0,0)==0);
    assert(p.done);
    puts("PASS: relative position, large origin precision, direction/overshoot, speed cap, settle/latch, zero and count limits");
}
