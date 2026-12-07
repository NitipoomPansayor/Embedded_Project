#include "unit.h"
#include "link.h"

/* Feed a string byte by byte; returns how many complete lines came out, last one in `last`. */
static int feed(link_rx_t *rx, const char *s, char last[LINK_MAX_LINE + 1u])
{
  int lines = 0;
  char line[LINK_MAX_LINE + 1u];
  for (; *s; s++)
  {
    if (link_rx_push(rx, *s, line))
    {
      lines++;
      strcpy(last, line);
    }
  }
  return lines;
}

static void rx_assembles_lines(void)
{
  link_rx_t rx;
  char last[LINK_MAX_LINE + 1u] = "";
  link_rx_init(&rx);
  CHECK_EQ(feed(&rx, "SET,4\r\n", last), 1);
  CHECK_STR(last, "SET,4");
  CHECK_EQ(feed(&rx, "CA", last), 0);           /* split across two UART chunks */
  CHECK_EQ(feed(&rx, "P,30\n", last), 1);
  CHECK_STR(last, "CAP,30");
  CHECK_EQ(feed(&rx, "\n\r\n", last), 0);       /* empty lines are ignored */
  CHECK_EQ(feed(&rx, "GET\nGET\n", last), 2);
}

static void rx_drops_overlong_lines(void)
{
  link_rx_t rx;
  char last[LINK_MAX_LINE + 1u] = "";
  link_rx_init(&rx);
  CHECK_EQ(feed(&rx, "SET,1234567890123456789012345678901\n", last), 0); /* 33 chars */
  CHECK_EQ(feed(&rx, "SET,7\n", last), 1);   /* the next line is fine again */
  CHECK_STR(last, "SET,7");
  char exact[LINK_MAX_LINE + 2u];
  memset(exact, 'A', LINK_MAX_LINE);
  exact[LINK_MAX_LINE] = '\n';
  exact[LINK_MAX_LINE + 1u] = '\0';
  CHECK_EQ(feed(&rx, exact, last), 1);       /* exactly 32 chars is allowed */
}

static void parse_valid_messages(void)
{
  link_msg_t m;
  CHECK(link_parse("SET,0", &m));
  CHECK_EQ(m.type, LINK_MSG_SET);
  CHECK_EQ(m.value, 0);
  CHECK(link_parse("SET,10000", &m));
  CHECK_EQ(m.value, 10000);
  CHECK(link_parse("CAP,30", &m));
  CHECK_EQ(m.type, LINK_MSG_CAP);
  CHECK_EQ(m.value, 30);
  CHECK(link_parse("SET,007", &m));
  CHECK_EQ(m.value, 7);
  CHECK(link_parse("GET", &m));
  CHECK_EQ(m.type, LINK_MSG_GET);
}

static void parse_rejects_junk(void)
{
  link_msg_t m;
  const char *bad[] = {"", "SET", "SET,", "SET,-1", "SET,+1", "SET,1.5", "SET, 4", "SET,4 ",
                       "SET,10001", "SET,99999", "SET,123456", "set,4", "GET,1", "GETX",
                       "CAP,abc", "CNT,4,IN", "HELLO", "SET,4,5"};
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
  {
    if (link_parse(bad[i], &m))
    {
      unit_failures++;
      printf("  FAIL accepted \"%s\"\n", bad[i]);
    }
    unit_checks++;
  }
}

static void format_messages(void)
{
  char out[40];
  CHECK_EQ(link_fmt_hello(out, sizeof out), 6);
  CHECK_STR(out, "HELLO\n");
  link_fmt_cnt(out, sizeof out, 5, LINK_REASON_IN);
  CHECK_STR(out, "CNT,5,IN\n");
  link_fmt_cnt(out, sizeof out, 0, LINK_REASON_BTN);
  CHECK_STR(out, "CNT,0,BTN\n");
  CHECK_EQ(link_fmt_cnt(out, sizeof out, 10000, LINK_REASON_SYNC), 15);
  CHECK_STR(out, "CNT,10000,SYNC\n");
  link_fmt_cnt(out, sizeof out, 4, LINK_REASON_SET);
  CHECK_STR(out, "CNT,4,SET\n");
  link_fmt_cnt(out, sizeof out, 3, LINK_REASON_OUT);
  CHECK_STR(out, "CNT,3,OUT\n");
  link_fmt_err(out, sizeof out, LINK_ERR_BEAM);
  CHECK_STR(out, "ERR,BEAM\n");
  link_fmt_err(out, sizeof out, LINK_ERR_US);
  CHECK_STR(out, "ERR,US\n");
  char tiny[5];
  CHECK_EQ(link_fmt_cnt(tiny, sizeof tiny, 123, LINK_REASON_IN), 4);  /* truncated, terminated */
  CHECK_STR(tiny, "CNT,");
}

static void room_next_and_sns(void)
{
  link_msg_t m;
  CHECK(link_parse("ROOM,1", &m));
  CHECK_EQ(m.type, LINK_MSG_ROOM);
  CHECK_EQ(m.value, 1);
  CHECK(link_parse("ROOM,3", &m));
  CHECK_EQ(m.value, 3);
  CHECK(!link_parse("ROOM,0", &m));
  CHECK(!link_parse("ROOM,10", &m));
  CHECK(!link_parse("ROOM,", &m));
  CHECK(!link_parse("ROOM", &m));
  char out[40];
  CHECK_EQ(link_fmt_next(out, sizeof out), 5);
  CHECK_STR(out, "NEXT\n");
  link_fmt_sns(out, sizeof out, 3000, LINK_SNS_CLEAR, 30, LINK_SNS_CLEAR);
  CHECK_STR(out, "SNS,3000,C,30,C\n");
  link_fmt_sns(out, sizeof out, 70, LINK_SNS_BLOCKED, -1, LINK_SNS_NOECHO);
  CHECK_STR(out, "SNS,70,B,-1,E\n");
  CHECK(link_fmt_sns(out, sizeof out, 4095, LINK_SNS_MISALIGNED, 400, LINK_SNS_BLOCKED) <= LINK_MAX_LINE + 1u);
  link_fmt_sns(out, sizeof out, 9999, LINK_SNS_CLEAR, -50, LINK_SNS_CLEAR); /* clamped */
  CHECK_STR(out, "SNS,4095,C,-1,C\n");
}

void test_link(void)
{
  RUN(room_next_and_sns);
  RUN(rx_assembles_lines);
  RUN(rx_drops_overlong_lines);
  RUN(parse_valid_messages);
  RUN(parse_rejects_junk);
  RUN(format_messages);
}
