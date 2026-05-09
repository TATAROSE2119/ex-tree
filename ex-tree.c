#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif
#define _DEFAULT_SOURCE

#include <dirent.h>
#include <getopt.h>
// #include <magic.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_DEPTH 128
#define PATH_MAX_LEN 4096
#define NUM_THREADS 8 // 线程池大小

// 全局配置结构体
typedef struct {
        int max_depth;
        int show_hidden;
        int dirs_only;
        int use_color;
} Config;

Config cfg = {MAX_DEPTH, 0, 0, 1};

#define COLOR_RESET "\033[0m"
#define COLOR_DIR "\033[1;34m"
#define COLOR_EXEC "\033[1;32m"
#define COLOR_SYMLINK "\033[1;36m"
#define COLOR_GRAY "\033[90m"

// ==========================================
// 线程池组件 (Thread Pool)
// ==========================================

// 任务节点
typedef struct Task {
        char path[PATH_MAX_LEN];
        char *result_buf; // 指向结果存储区的指针
        size_t max_len;
        struct Task *next;
} Task;

pthread_t workers[NUM_THREADS];
// magic_t thread_cookies[NUM_THREADS]; // 每个线程专属的 libmagic 句柄

pthread_mutex_t pool_lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond_task_ready = PTHREAD_COND_INITIALIZER;
pthread_cond_t cond_dir_done = PTHREAD_COND_INITIALIZER;

Task *queue_head = NULL;
Task *queue_tail = NULL;
int pending_tasks = 0; // 当前正在处理或排队的任务数
int pool_shutdown = 0;

// 精简 ELF 和其他文件信息 (保留你的优化逻辑)
void get_custom_magic(const char *path, char *buf, size_t max_len) {
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
                snprintf(buf, max_len, "permission denied");
                return;
        }

        unsigned char head[32] = {0};
        ssize_t bytes = read(fd, head, sizeof(head));
        close(fd);

        if (bytes < 4) {
                snprintf(buf, max_len, "empty or unknown");
                return;
        }

        // 1. ELF 文件深度解析 (抓取位数和架构)
        if (head[0] == 0x7F && head[1] == 'E' && head[2] == 'L' &&
            head[3] == 'F') {
                int bits = (head[4] == 1) ? 32 : (head[4] == 2) ? 64 : 0;
                int arch_byte = head[18]; // ELF 头部第 18 字节是 e_machine

                const char *arch = "unknown";
                if (arch_byte == 0x3E)
                        arch = "x86-64";
                else if (arch_byte == 0x28)
                        arch = "ARM";
                else if (arch_byte == 0xB7)
                        arch = "AArch64";
                else if (arch_byte == 0xF3)
                        arch = "RISC-V"; // 完美适配你的交叉编译环境

                snprintf(buf, max_len, "ELF%d %s", bits, arch);
                return;
        }

        // 2. GZIP 压缩包 (如你的 Image.gz)
        if (head[0] == 0x1F && head[1] == 0x8B) {
                snprintf(buf, max_len, "gzip compressed data");
                return;
        }

        // 3. PE32+ (EFI 应用程序，如你的 Linux Kernel Image)
        if (head[0] == 'M' && head[1] == 'Z') {
                snprintf(buf, max_len, "PE32+ executable (EFI)");
                return;
        }

        // 4. 脚本文件 (包含 Shebang)
        if (head[0] == '#' && head[1] == '!') {
                snprintf(buf, max_len, "POSIX shell script");
                return;
        }

        // 5. 纯文本与二进制的保底检测
        int is_text = 1;
        for (int i = 0; i < bytes; i++) {
                // 如果前 32 个字节里有空字符(0x00)，大概率是二进制数据
                if (head[i] == 0) {
                        is_text = 0;
                        break;
                }
        }

        if (is_text)
                snprintf(buf, max_len, "ASCII text");
        else
                snprintf(buf, max_len, "data");
}
// 消费者线程逻辑
void *worker_thread(void *arg) {
        (void)arg; // 压榨警告，我们不再需要专属的 cookie id 了

        while (1) {
                pthread_mutex_lock(&pool_lock);
                while (!queue_head && !pool_shutdown) {
                        pthread_cond_wait(&cond_task_ready, &pool_lock);
                }
                if (pool_shutdown && !queue_head) {
                        pthread_mutex_unlock(&pool_lock);
                        break;
                }

                Task *t = queue_head;
                queue_head = t->next;
                if (!queue_head)
                        queue_tail = NULL;
                pthread_mutex_unlock(&pool_lock);

                // 调用我们自己的极速无锁解析器
                get_custom_magic(t->path, t->result_buf, t->max_len);

                pthread_mutex_lock(&pool_lock);
                pending_tasks--;
                if (pending_tasks == 0) {
                        pthread_cond_signal(&cond_dir_done);
                }
                pthread_mutex_unlock(&pool_lock);
                free(t);
        }
        return NULL;
}
// 提交任务到队列
void pool_submit(const char *path, char *result_buf, size_t max_len) {
        Task *t = malloc(sizeof(Task));
        strncpy(t->path, path, PATH_MAX_LEN - 1);
        t->path[PATH_MAX_LEN - 1] = '\0';
        t->result_buf = result_buf;
        t->max_len = max_len;
        t->next = NULL;

        pthread_mutex_lock(&pool_lock);
        if (queue_tail)
                queue_tail->next = t;
        else
                queue_head = t;
        queue_tail = t;
        pending_tasks++;
        pthread_cond_signal(&cond_task_ready);
        pthread_mutex_unlock(&pool_lock);
}

// 阻塞等待当前批次（目录）所有任务完成
void pool_wait_dir_tasks() {
        pthread_mutex_lock(&pool_lock);
        while (pending_tasks > 0) {
                pthread_cond_wait(&cond_dir_done, &pool_lock);
        }
        pthread_mutex_unlock(&pool_lock);
}

// ==========================================
// 业务逻辑
// ==========================================

// 过滤和辅助函数... (保持不变)
int filter_files(const struct dirent *entry) {
        if (!cfg.show_hidden && entry->d_name[0] == '.')
                return 0;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                return 0;
        if (cfg.dirs_only && entry->d_type != DT_DIR &&
            entry->d_type != DT_UNKNOWN)
                return 0;
        return 1;
}

void get_permissions(mode_t mode, char *str) {
        strcpy(str, "----------");
        if (S_ISDIR(mode))
                str[0] = 'd';
        else if (S_ISLNK(mode))
                str[0] = 'l';
        else if (S_ISCHR(mode))
                str[0] = 'c';
        else if (S_ISBLK(mode))
                str[0] = 'b';
        if (mode & S_IRUSR)
                str[1] = 'r';
        if (mode & S_IWUSR)
                str[2] = 'w';
        if (mode & S_IXUSR)
                str[3] = 'x';
        if (mode & S_IRGRP)
                str[4] = 'r';
        if (mode & S_IWGRP)
                str[5] = 'w';
        if (mode & S_IXGRP)
                str[6] = 'x';
        if (mode & S_IROTH)
                str[7] = 'r';
        if (mode & S_IWOTH)
                str[8] = 'w';
        if (mode & S_IXOTH)
                str[9] = 'x';
}

void get_human_size(off_t size, char *buf) {
        const char *units[] = {"B", "K", "M", "G"};
        int i = 0;
        double s = size;
        while (s >= 1024 && i < 3) {
                s /= 1024;
                i++;
        }
        if (i == 0)
                snprintf(buf, 10, "%lldB", (long long)size);
        else
                snprintf(buf, 10, "%.1f%s", s, units[i]);
}
// 辅助函数：将时间戳格式化为 YYYY-MM-DD HH:MM
void get_time_str(time_t mtime, char *buf, size_t max_len) {
        struct tm tm_info;
        // 使用线程安全的 localtime_r
        if (localtime_r(&mtime, &tm_info) != NULL) {
                strftime(buf, max_len, "%Y-%m-%d %H:%M", &tm_info);
        } else {
                snprintf(buf, max_len, "unknown time");
        }
}
const char *get_color(mode_t mode) {
        if (!cfg.use_color)
                return "";
        if (S_ISDIR(mode))
                return COLOR_DIR;
        if (S_ISLNK(mode))
                return COLOR_SYMLINK;
        if (mode & (S_IXUSR | S_IXGRP | S_IXOTH))
                return COLOR_EXEC;
        return "";
}

/**
 * 多线程 Fork-Join 树遍历引擎
 */
void print_tree(char *path_buf, size_t path_len, int depth,
                int *is_last_array) {
        if (depth >= cfg.max_depth)
                return;

        struct dirent **namelist;
        int n = scandir(path_buf, &namelist, filter_files, alphasort);
        if (n < 0)
                return;

        // === 阶段 1: 派发任务 (Fork) ===
        // 为当前目录下的所有文件动态分配一块连续内存，用于保存 worker
        // 线程的计算结果
        char(*magic_results)[64] = calloc(n, sizeof(*magic_results));
        struct stat *stats = calloc(n, sizeof(struct stat));

        for (int i = 0; i < n; i++) {
                size_t name_len = strlen(namelist[i]->d_name);
                if (path_len + name_len + 2 >= PATH_MAX_LEN)
                        continue;

                path_buf[path_len] = '/';
                strcpy(path_buf + path_len + 1, namelist[i]->d_name);

                lstat(path_buf, &stats[i]);

                // 如果是文件或软链，交给线程池处理；如果是目录，直接写死
                // "directory" 提高速度
                if (!S_ISDIR(stats[i].st_mode)) {
                        pool_submit(path_buf, magic_results[i], 64);
                } else {
                        strcpy(magic_results[i], "directory");
                }
                path_buf[path_len] = '\0'; // 恢复路径
        }

        // === 阶段 2: 屏障等待 (Join) ===
        // 阻塞主线程，直到线程池把当前目录下的所有文件扫描完毕
        pool_wait_dir_tasks();

        // === 阶段 3: 顺序渲染与递归 ===
        for (int i = 0; i < n; i++) {
                int is_last = (i == n - 1);
                char tree_prefix[1024] = "";

                for (int j = 0; j < depth; j++) {
                        if (is_last_array[j])
                                strcat(tree_prefix, "    ");
                        else
                                strcat(tree_prefix, "│   ");
                }
                if (is_last)
                        strcat(tree_prefix, "└── ");
                else
                        strcat(tree_prefix, "├── ");

                char perms[12] = "----------";
                char size_str[16] = "-";
                char time_str[24] = "-";

                get_permissions(stats[i].st_mode, perms);
                get_human_size(stats[i].st_size, size_str);
                get_time_str(stats[i].st_mtime, time_str,
                             sizeof(time_str)); // ++ 新增：获取时间

                const char *color = get_color(stats[i].st_mode);
                const char *reset = cfg.use_color ? COLOR_RESET : "";
                const char *gray = cfg.use_color ? COLOR_GRAY : "";

                // 注意这里已经去掉了之前的 │，实现了无边框设计
                printf("%s%10s %6s %16s %-28.28s  %s%s%s%s%s\n", gray, perms,
                       size_str, time_str, magic_results[i], reset, tree_prefix,
                       color, namelist[i]->d_name, reset);

                int is_dir = (namelist[i]->d_type == DT_DIR) ||
                             (namelist[i]->d_type == DT_UNKNOWN &&
                              S_ISDIR(stats[i].st_mode));

                // 如果是目录，则递归进入下一层
                if (is_dir) {
                        size_t name_len = strlen(namelist[i]->d_name);
                        path_buf[path_len] = '/';
                        strcpy(path_buf + path_len + 1, namelist[i]->d_name);

                        is_last_array[depth] = is_last;
                        print_tree(path_buf, path_len + 1 + name_len, depth + 1,
                                   is_last_array);

                        path_buf[path_len] = '\0';
                }
                free(namelist[i]);
        }

        free(namelist);
        free(magic_results);
        free(stats);
}

int main(int argc, char **argv) {
        int opt;
        while ((opt = getopt(argc, argv, "aL:d")) != -1) {
                switch (opt) {
                case 'a':
                        cfg.show_hidden = 1;
                        break;
                case 'L':
                        cfg.max_depth = atoi(optarg);
                        break;
                case 'd':
                        cfg.dirs_only = 1;
                        break;
                default:
                        return 1;
                }
        }

        if (!isatty(STDOUT_FILENO))
                cfg.use_color = 0;

        // 1. 初始化线程池和专属 magic 句柄
        for (int i = 0; i < NUM_THREADS; i++) {
                // thread_cookies[i] = magic_open(MAGIC_NONE | MAGIC_SYMLINK);
                // if (!thread_cookies[i] ||
                //     magic_load(thread_cookies[i], NULL) != 0) {
                //         fprintf(stderr, "Error init libmagic for thread
                //         %d\n",
                //                 i);
                //         return 1;
                // }
                pthread_create(&workers[i], NULL, worker_thread,
                               (void *)(long)i);
        }

        const char *target_dir = (optind < argc) ? argv[optind] : ".";
        char path_buf[PATH_MAX_LEN];
        strncpy(path_buf, target_dir, PATH_MAX_LEN - 1);
        path_buf[PATH_MAX_LEN - 1] = '\0';
        size_t initial_len = strlen(path_buf);
        if (initial_len > 1 && path_buf[initial_len - 1] == '/') {
                path_buf[initial_len - 1] = '\0';
                initial_len--;
        }
        struct stat root_st;
        char root_time[24] = "-";
        if (lstat(target_dir, &root_st) == 0) {
                get_time_str(root_st.st_mtime, root_time, sizeof(root_time));
        }

        const char *reset = cfg.use_color ? COLOR_RESET : "";
        const char *gray = cfg.use_color ? COLOR_GRAY : "";
        printf("%s%10s %6s %16s %-28.28s  %s%s\n", gray, "directory", "-", root_time,
               "directory", reset, target_dir);

        int is_last_array[MAX_DEPTH] = {0};

        // 2. 启动扫描引擎
        print_tree(path_buf, initial_len, 0, is_last_array);

        // 3. 安全销毁线程池
        pthread_mutex_lock(&pool_lock);
        pool_shutdown = 1;
        pthread_cond_broadcast(&cond_task_ready);
        pthread_mutex_unlock(&pool_lock);

        for (int i = 0; i < NUM_THREADS; i++) {
                pthread_join(workers[i], NULL);
                // magic_close(thread_cookies[i]);
        }

        return 0;
}