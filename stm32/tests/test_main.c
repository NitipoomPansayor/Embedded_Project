#include "unit.h"

int unit_failures = 0;
int unit_checks = 0;

void test_counter(void);
void test_sensor_logic(void);
void test_link(void);
void test_button(void);

int main(void)
{
  test_counter();
  test_sensor_logic();
  test_link();
  test_button();
  printf("\n%d checks, %d failed\n", unit_checks, unit_failures);
  return unit_failures == 0 ? 0 : 1;
}
