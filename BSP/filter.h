#ifndef _FILTER_H_
#define _FILTER_H_ /* 头文件保护，防止重复包含。 */

void ComplementaryFilter(float acc_angle, float gyro);
float ComplementaryFilter_GetPitch(void);


#endif // _FILTER_H_
