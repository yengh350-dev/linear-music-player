#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct Track {
    size_t id;
    char *title;
    struct Track *next;
} Track;

typedef struct {
    Track *first;
    Track *last;
    size_t count;
} Catalog;

typedef struct Item {
    const Track *track;
    struct Item *next;
} Item;

typedef struct {
    Item *front;
    Item *rear;
    size_t size;
} Queue;

typedef struct {
    Queue active;
    Queue scratch;
} History;

typedef struct {
    Catalog catalog;
    Queue upcoming;
    History history;
    uint64_t rng;
} Player;

static bool catalog_add(Catalog *catalog, const char *title)
{
    size_t length = strlen(title) + 1;
    Track *track = malloc(sizeof *track);
    if (!track) return false;
    track->title = malloc(length);
    if (!track->title) {
        free(track);
        return false;
    }
    memcpy(track->title, title, length);
    track->id = ++catalog->count;
    track->next = NULL;
    if (catalog->last) catalog->last->next = track;
    else catalog->first = track;
    catalog->last = track;
    return true;
}

static void enqueue(Queue *queue, Item *item)
{
    item->next = NULL;
    if (queue->rear) queue->rear->next = item;
    else queue->front = item;
    queue->rear = item;
    ++queue->size;
}

static Item *dequeue(Queue *queue)
{
    Item *item = queue->front;
    if (!item) return NULL;
    queue->front = item->next;
    if (!queue->front) queue->rear = NULL;
    item->next = NULL;
    --queue->size;
    return item;
}

static bool append_track(Queue *queue, const Track *track)
{
    Item *item = malloc(sizeof *item);
    if (!item) return false;
    item->track = track;
    enqueue(queue, item);
    return true;
}

static void queue_clear(Queue *queue)
{
    Item *item;
    while ((item = dequeue(queue))) free(item);
}

static void history_push(History *history, Item *item)
{
    // The new entry goes first. Moving the old entries in FIFO order
    // preserves their relative order and keeps the newest one at the front.
    enqueue(&history->scratch, item);
    while (history->active.front)
        enqueue(&history->scratch, dequeue(&history->active));
    Queue empty = history->active;
    history->active = history->scratch;
    history->scratch = empty;
}

static Item *history_pop(History *history)
{
    return dequeue(&history->active);
}

static uint64_t random_word(uint64_t *state)
{
    // SplitMix64, a small seeded generator for reproducible demonstrations.
    uint64_t word = (*state += UINT64_C(0x9e3779b97f4a7c15));
    word = (word ^ (word >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    word = (word ^ (word >> 27)) * UINT64_C(0x94d049bb133111eb);
    return word ^ (word >> 31);
}

static size_t random_index(uint64_t *state, size_t count)
{
    uint64_t bound = count;
    // Reject the excess values before taking the remainder.
    uint64_t threshold = (UINT64_C(0) - bound) % bound;
    uint64_t word;
    do word = random_word(state); while (word < threshold);
    return (size_t)(word % bound);
}

static bool shuffle_queue(Queue *queue, uint64_t *state)
{
    if (queue->size < 2) return true;
    if (queue->size > SIZE_MAX / sizeof(const Track *)) return false;
    const Track **order = malloc(queue->size * sizeof *order);
    if (!order) return false;
    size_t n = 0;
    for (Item *item = queue->front; item; item = item->next)
        order[n++] = item->track;

    // Choose from the entire still-unshuffled prefix, including index i - 1.
    for (size_t i = n; i > 1; --i) {
        size_t j = random_index(state, i);
        const Track *saved = order[i - 1];
        order[i - 1] = order[j];
        order[j] = saved;
    }

    n = 0;
    for (Item *item = queue->front; item; item = item->next)
        item->track = order[n++];
    free(order);
    return true;
}

static bool catalog_queue(const Catalog *catalog, Queue *result)
{
    for (const Track *track = catalog->first; track; track = track->next) {
        if (append_track(result, track)) continue;
        queue_clear(result);
        return false;
    }
    return true;
}

static void print_track(const char *prefix, const Track *track)
{
    if (track) printf("%s%zu  %s\n", prefix, track->id, track->title);
    else printf("%s(none)\n", prefix);
}

static const Track *current(const Player *player)
{
    const Item *item = player->history.active.front;
    return item ? item->track : NULL;
}

static void play(Player *player)
{
    Item *item = dequeue(&player->upcoming);
    if (!item) {
        puts("No tracks in queue.");
        return;
    }
    history_push(&player->history, item);
    print_track("Playing: ", current(player));
}

static void back(Player *player)
{
    Item *item = history_pop(&player->history);
    if (!item) {
        puts("No playback history.");
        return;
    }
    // Put the undone track first so the next play resumes the same sequence.
    Queue *queue = &player->upcoming;
    item->next = queue->front;
    if (!queue->rear) queue->rear = item;
    queue->front = item;
    ++queue->size;
    print_track("Now: ", current(player));
}

static bool random_play(Player *player)
{
    if (!player->upcoming.front) {
        Queue replacement = {0};
        if (!catalog_queue(&player->catalog, &replacement)) return false;
        if (!shuffle_queue(&replacement, &player->rng)) {
            queue_clear(&replacement);
            return false;
        }
        player->upcoming = replacement;
    } else if (!shuffle_queue(&player->upcoming, &player->rng)) {
        return false;
    }
    play(player);
    return true;
}

static bool parse_number(const char *text, uintmax_t *number)
{
    if (!isdigit((unsigned char)*text)) return false;
    errno = 0;
    char *end;
    uintmax_t value = strtoumax(text, &end, 10);
    if (errno || *end) return false;
    *number = value;
    return true;
}

static void print_queue(const Queue *queue, const char *heading)
{
    printf("%s (%zu):\n", heading, queue->size);
    for (const Item *item = queue->front; item; item = item->next)
        print_track("  ", item->track);
}

static void help(void)
{
    puts("list | add TITLE | enqueue ID | load | queue | clear\n"
         "shuffle | random | play | back | now | history | help | quit");
}

static bool execute(Player *player, const char *cmd, const char *arg)
{
    bool ok = true;
    if (strcmp(cmd, "add") == 0 && *arg) {
        ok = catalog_add(&player->catalog, arg);
        if (ok) print_track("Added: ", player->catalog.last);
    } else if (strcmp(cmd, "enqueue") == 0 && *arg) {
        uintmax_t id;
        const Track *track = player->catalog.first;
        if (parse_number(arg, &id)) {
            while (track && track->id != id) track = track->next;
        } else track = NULL;
        if (!track) puts("Unknown track ID.");
        else {
            ok = append_track(&player->upcoming, track);
            if (ok) print_track("Queued: ", track);
        }
    } else if (*arg) {
        puts("Unexpected arguments. See help.");
    } else if (strcmp(cmd, "list") == 0) {
        for (const Track *track = player->catalog.first; track; track = track->next)
            print_track("", track);
    } else if (strcmp(cmd, "load") == 0) {
        Queue replacement = {0};
        ok = catalog_queue(&player->catalog, &replacement);
        if (ok) {
            queue_clear(&player->upcoming);
            player->upcoming = replacement;
            printf("Loaded %zu tracks.\n", replacement.size);
        }
    } else if (strcmp(cmd, "queue") == 0) print_queue(&player->upcoming, "Upcoming");
    else if (strcmp(cmd, "history") == 0) print_queue(&player->history.active, "History (newest first)");
    else if (strcmp(cmd, "shuffle") == 0) {
        ok = shuffle_queue(&player->upcoming, &player->rng);
        if (ok) printf("Shuffled %zu tracks.\n", player->upcoming.size);
    } else if (strcmp(cmd, "random") == 0) ok = random_play(player);
    else if (strcmp(cmd, "play") == 0) play(player);
    else if (strcmp(cmd, "back") == 0) back(player);
    else if (strcmp(cmd, "now") == 0) print_track("Now: ", current(player));
    else if (strcmp(cmd, "clear") == 0) {
        queue_clear(&player->upcoming);
        puts("Queue cleared.");
    } else if (strcmp(cmd, "help") == 0) help();
    else puts("Unknown command or missing argument. See help.");
    return ok;
}

static void clean_up(Player *player)
{
    queue_clear(&player->upcoming);
    queue_clear(&player->history.active);
    queue_clear(&player->history.scratch);
    Track *track = player->catalog.first;
    while (track) {
        Track *next = track->next;
        free(track->title);
        free(track);
        track = next;
    }
}

int main(int argc, char **argv)
{
    struct timespec now = {0};
    timespec_get(&now, TIME_UTC);
    Player player = {.rng = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec};
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("music-player [--seed UINT64]");
        help();
        return EXIT_SUCCESS;
    }
    if (argc != 1) {
        uintmax_t seed;
        if (argc != 3 || strcmp(argv[1], "--seed") || !parse_number(argv[2], &seed) || seed > UINT64_MAX) {
            fputs("Usage: music-player [--seed UINT64]\n", stderr);
            return EXIT_FAILURE;
        }
        player.rng = (uint64_t)seed;
    }

    const char *titles[] = {"Morning Relay", "Paper Boats", "Quiet Avenue", "Night Junction", "First Light"};
    bool ok = true;
    for (size_t i = 0; i < sizeof titles / sizeof titles[0] && ok; ++i)
        ok = catalog_add(&player.catalog, titles[i]);
    if (ok) puts("Music Player | help lists commands");

    char line[1024];
    while (ok && fgets(line, sizeof line, stdin)) {
        if (!strchr(line, '\n') && !feof(stdin)) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {}
            puts("Command too long.");
            continue;
        }
        line[strcspn(line, "\r\n")] = '\0';
        char *cmd = line;
        while (isspace((unsigned char)*cmd)) ++cmd;
        if (!*cmd) continue;
        char *arg = cmd;
        while (*arg && !isspace((unsigned char)*arg)) ++arg;
        if (*arg) *arg++ = '\0';
        while (isspace((unsigned char)*arg)) ++arg;
        char *end = arg + strlen(arg);
        while (end > arg && isspace((unsigned char)end[-1])) *--end = '\0';
        if (!*arg && strcmp(cmd, "quit") == 0) break;
        ok = execute(&player, cmd, arg);
    }
    if (!ok) fputs("Out of memory.\n", stderr);
    if (ferror(stdin)) fputs("Cannot read commands.\n", stderr);
    clean_up(&player);
    return ok && !ferror(stdin) ? EXIT_SUCCESS : EXIT_FAILURE;
}
