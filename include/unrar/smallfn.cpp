#include "rar.hpp"

int ToPercent(int64 N1,int64 N2)
{
  if (N2<N1)
    return 100;
  return ToPercentUnlim(N1,N2);
}


// Allows the percent larger than 100.
int ToPercentUnlim(int64 N1,int64 N2)
{
  if (N1 <= 0 || N2 <= 0)
    return 0;

  int64_t v;

  if (N1 <= INT64_MAX / 100)
    v = N1 * 100 / N2;
  else
  {
    int64_t d = (N2 > 100) ? (N2 / 100) : 1;
    v = N1 / d;
  }

  return v > INT_MAX ? INT_MAX : (int)v;
}
