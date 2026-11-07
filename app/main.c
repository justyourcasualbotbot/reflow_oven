/*
 * app/main.c — user entry point (task P0.S2.T1).
 *
 * Thin by design: the user entry only boots the application; the
 * implementation lives in src/app/app_main.c (hidden implementation).
 * The matching interface header (app_main.h) lands with the next task; until
 * then the prototype is declared here.
 */

void app_main(void);

int main(void)
{
    app_main();
    return 0;
}
