#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define WIDTH 60
#define HEIGHT 24
#define BRICK_ROWS 5
#define BRICK_COLS 10
#define BRICK_W 5
#define PADDLE_W 10
#define INPUT_HOLD_TICKS 16
#define PADDLE_Y (HEIGHT - 3)
#define FPS_60_US 16666
#define FPS_120_US 8333
#define FPS_150_US 6666
#define FPS_NOTICE_FRAMES 120
#define BALL_NOTICE_FRAMES 120
#define PADDLE_NOTICE_FRAMES 120

typedef struct {
    int x;
    int y;
    int dx;
    int dy;
} Ball;

static struct termios original_termios;
static int bricks[BRICK_ROWS][BRICK_COLS];
static int score = 0;
static int lives = 3;
static int paddle_x = (WIDTH - PADDLE_W) / 2;
static int paddle_dir = 0;
static int paddle_hold = 0;
static int paddle_speed = 2;
static int frame_us = FPS_120_US;
static int ball_speed = 2;
static int current_fps = 120;
static int fps_notice_frames = 0;
static int ball_notice_frames = 0;
static int paddle_notice_frames = 0;
static Ball ball;

static void die(const char *message) {
    perror(message);
    exit(EXIT_FAILURE);
}

static void restore_terminal(void) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_termios);
    printf("\033[?25h\033[0m\033[?1049l");
    fflush(stdout);
}

static void setup_terminal(void) {
    struct termios raw;

    if (tcgetattr(STDIN_FILENO, &original_termios) == -1) {
        die("tcgetattr");
    }
    atexit(restore_terminal);

    raw = original_termios;
    raw.c_lflag &= (tcflag_t) ~(ECHO | ICANON);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) {
        die("tcsetattr");
    }

    printf("\033[?1049h\033[2J\033[?25l");
    fflush(stdout);
}

static int key_pressed(void) {
    fd_set readfds;
    struct timeval tv = {0, 0};

    FD_ZERO(&readfds);
    FD_SET(STDIN_FILENO, &readfds);

    return select(STDIN_FILENO + 1, &readfds, NULL, NULL, &tv) > 0;
}

static int read_key(void) {
    unsigned char ch;

    if (!key_pressed()) {
        return 0;
    }
    if (read(STDIN_FILENO, &ch, 1) != 1) {
        return 0;
    }

    if (ch == '\033') {
        unsigned char seq[2];
        if (read(STDIN_FILENO, &seq[0], 1) != 1) {
            return '\033';
        }
        if (read(STDIN_FILENO, &seq[1], 1) != 1) {
            return '\033';
        }
        if (seq[0] == '[' && seq[1] == 'D') {
            return 'a';
        }
        if (seq[0] == '[' && seq[1] == 'C') {
            return 'd';
        }
        return 0;
    }

    return ch;
}

static void reset_ball(void) {
    ball.x = WIDTH / 2;
    ball.y = HEIGHT - 5;
    ball.dx = (rand() % 2 == 0) ? -1 : 1;
    ball.dy = -1;
    paddle_x = (WIDTH - PADDLE_W) / 2;
}

static void init_game(void) {
    int r;
    int c;

    srand((unsigned int) time(NULL));
    score = 0;
    lives = 3;
    paddle_dir = 0;
    paddle_hold = 0;
    fps_notice_frames = 0;
    ball_notice_frames = 0;
    paddle_notice_frames = 0;
    for (r = 0; r < BRICK_ROWS; r++) {
        for (c = 0; c < BRICK_COLS; c++) {
            bricks[r][c] = 1;
        }
    }
    reset_ball();
}

static int remaining_bricks(void) {
    int r;
    int c;
    int count = 0;

    for (r = 0; r < BRICK_ROWS; r++) {
        for (c = 0; c < BRICK_COLS; c++) {
            count += bricks[r][c];
        }
    }
    return count;
}

static void set_fps(int fps) {
    if (current_fps == fps) {
        return;
    }

    current_fps = fps;
    if (fps == 60) {
        frame_us = FPS_60_US;
    } else if (fps == 120) {
        frame_us = FPS_120_US;
    } else if (fps == 150) {
        frame_us = FPS_150_US;
    }
    fps_notice_frames = FPS_NOTICE_FRAMES;
}

static int ball_ticks_for_current_speed(void) {
    if (ball_speed == 1) {
        return current_fps / 20;
    }
    if (ball_speed == 2) {
        return current_fps / 30;
    }
    return current_fps / 45;
}

static void set_ball_speed(int speed) {
    if (ball_speed == speed) {
        return;
    }
    ball_speed = speed;
    ball_notice_frames = BALL_NOTICE_FRAMES;
}

static void set_paddle_speed(int speed) {
    if (paddle_speed == speed) {
        return;
    }
    paddle_speed = speed;
    paddle_notice_frames = PADDLE_NOTICE_FRAMES;
}

static void draw(void) {
    char screen[HEIGHT][WIDTH + 1];
    char output[8192];
    size_t used = 0;
    int y;
    int x;
    int r;
    int c;
    int i;
    int bricks_left = remaining_bricks();

    for (y = 0; y < HEIGHT; y++) {
        for (x = 0; x < WIDTH; x++) {
            if (y == 0 || y == HEIGHT - 1 || x == 0 || x == WIDTH - 1) {
                screen[y][x] = '#';
            } else {
                screen[y][x] = ' ';
            }
        }
        screen[y][WIDTH] = '\0';
    }

    for (r = 0; r < BRICK_ROWS; r++) {
        for (c = 0; c < BRICK_COLS; c++) {
            if (!bricks[r][c]) {
                continue;
            }
            y = 2 + r;
            x = 3 + c * BRICK_W;
            for (i = 0; i < BRICK_W - 1; i++) {
                screen[y][x + i] = '=';
            }
        }
    }

    for (i = 0; i < PADDLE_W; i++) {
        screen[PADDLE_Y][paddle_x + i] = '_';
    }
    screen[ball.y][ball.x] = 'O';

    used += (size_t) snprintf(output + used, sizeof(output) - used,
                              "\033[HScore: %d  Lives: %d  Bricks: %d  FPS: %d  Ball: %d  Paddle: %d  1-3 FPS 4-6 Ball Z/X/C Paddle R Retry Q\n",
                              score, lives, bricks_left, current_fps, ball_speed, paddle_speed);
    for (y = 0; y < HEIGHT; y++) {
        used += (size_t) snprintf(output + used, sizeof(output) - used, "%s\n", screen[y]);
    }
    if (fps_notice_frames > 0) {
        used += (size_t) snprintf(output + used, sizeof(output) - used,
                                  "\033[%d;%dHFPS%d",
                                  HEIGHT / 2, (WIDTH - 6) / 2, current_fps);
    } else if (ball_notice_frames > 0) {
        used += (size_t) snprintf(output + used, sizeof(output) - used,
                                  "\033[%d;%dHBALL%d",
                                  HEIGHT / 2, (WIDTH - 5) / 2, ball_speed);
    } else if (paddle_notice_frames > 0) {
        used += (size_t) snprintf(output + used, sizeof(output) - used,
                                  "\033[%d;%dHPADDLE%d",
                                  HEIGHT / 2, (WIDTH - 7) / 2, paddle_speed);
    }
    write(STDOUT_FILENO, output, used);
}

static void show_start_message(void) {
    printf("\033[2J\033[%d;%dH[Basic FPS120]",
           HEIGHT / 2, (WIDTH - 14) / 2);
    fflush(stdout);
    usleep(5000000);
}

static void handle_input(int *running) {
    int reads = 0;
    int key;

    while (reads++ < 16 && (key = read_key()) != 0) {
        if (key == 'q' || key == 'Q') {
            *running = 0;
        } else if (key == 'a' || key == 'A') {
            paddle_dir = -1;
            paddle_hold = INPUT_HOLD_TICKS;
        } else if (key == 'd' || key == 'D') {
            paddle_dir = 1;
            paddle_hold = INPUT_HOLD_TICKS;
        } else if (key == '1') {
            set_fps(60);
        } else if (key == '2') {
            set_fps(120);
        } else if (key == '3') {
            set_fps(150);
        } else if (key == '4') {
            set_ball_speed(1);
        } else if (key == '5') {
            set_ball_speed(2);
        } else if (key == '6') {
            set_ball_speed(3);
        } else if (key == 'z' || key == 'Z') {
            set_paddle_speed(1);
        } else if (key == 'x' || key == 'X') {
            set_paddle_speed(2);
        } else if (key == 'c' || key == 'C') {
            set_paddle_speed(3);
        }
    }

    if (paddle_hold > 0) {
        paddle_x += paddle_dir * paddle_speed;
        paddle_hold--;

        if (paddle_x < 1) {
            paddle_x = 1;
        }
        if (paddle_x + PADDLE_W > WIDTH - 1) {
            paddle_x = WIDTH - 1 - PADDLE_W;
        }
    }
}

static void bounce_from_paddle(void) {
    int hit = ball.x - paddle_x;

    ball.dy = -1;
    if (hit < PADDLE_W / 3) {
        ball.dx = -1;
    } else if (hit > (PADDLE_W * 2) / 3) {
        ball.dx = 1;
    }
}

static void update_ball(void) {
    int next_x = ball.x + ball.dx;
    int next_y = ball.y + ball.dy;
    int brick_r;
    int brick_c;

    if (next_x <= 1 || next_x >= WIDTH - 2) {
        ball.dx *= -1;
        next_x = ball.x + ball.dx;
    }
    if (next_y <= 1) {
        ball.dy *= -1;
        next_y = ball.y + ball.dy;
    }

    brick_r = next_y - 2;
    brick_c = (next_x - 3) / BRICK_W;
    if (brick_r >= 0 && brick_r < BRICK_ROWS &&
        brick_c >= 0 && brick_c < BRICK_COLS &&
        next_x >= 3 && bricks[brick_r][brick_c]) {
        bricks[brick_r][brick_c] = 0;
        score += 10;
        ball.dy *= -1;
        next_y = ball.y + ball.dy;
    }

    if (next_y == PADDLE_Y &&
        next_x >= paddle_x &&
        next_x < paddle_x + PADDLE_W) {
        bounce_from_paddle();
        next_x = ball.x + ball.dx;
        next_y = PADDLE_Y - 1;
    }

    ball.x = next_x;
    ball.y = next_y;

    if (ball.y >= HEIGHT - 1) {
        lives--;
        reset_ball();
        usleep(450000);
    }
}

static int wait_for_retry(const char *message) {
    int key;

    while (1) {
        draw();
        printf("\033[%d;%dH%s", HEIGHT / 2, (WIDTH - (int) strlen(message)) / 2, message);
        printf("\033[%d;%dHFinal score: %d", HEIGHT / 2 + 1, (WIDTH - 14) / 2, score);
        printf("\033[%d;%dHRetry is R", HEIGHT / 2 + 2, (WIDTH - 10) / 2);
        printf("\033[%d;%dHQ quits", HEIGHT / 2 + 3, (WIDTH - 7) / 2);
        fflush(stdout);

        key = read_key();
        if (key == 'r' || key == 'R') {
            return 1;
        }
        if (key == 'q' || key == 'Q') {
            return 0;
        }
        usleep(30000);
    }
}

int main(void) {
    int running = 1;
    int ball_tick = 0;

    setup_terminal();
    show_start_message();

    while (running) {
        init_game();
        ball_tick = 0;

        while (running && lives > 0 && remaining_bricks() > 0) {
            handle_input(&running);
            if (++ball_tick >= ball_ticks_for_current_speed()) {
                update_ball();
                ball_tick = 0;
            }
            draw();
            if (fps_notice_frames > 0) {
                fps_notice_frames--;
            }
            if (ball_notice_frames > 0) {
                ball_notice_frames--;
            }
            if (paddle_notice_frames > 0) {
                paddle_notice_frames--;
            }
            usleep((useconds_t) frame_us);
        }

        if (!running) {
            break;
        }
        if (remaining_bricks() == 0) {
            running = wait_for_retry("You cleared all blocks!");
        } else if (lives <= 0) {
            running = wait_for_retry("Game over");
        }
    }

    return 0;
}
