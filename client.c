// Example of TCP Client tictactoe NxN
// this client implements a standard minmax with alpha/beta pruning algorithm
// - the "Estimation function" is a line/window heuristic (see estimation())
// - the "timeout" is enforced via iterative deepening + SIGALRM (see machinejoue())
// Hidouci & Hadim / TP3 TPRO / 2CS / ESI 2025
//
// Modifications by Ansam:
//  1) estimation() : window-based heuristic scoring for M-in-a-row games
//  2) machinejoue() : iterative deepening over depth = 1..HMAX, interrupted
//                      by a SIGALRM fired ~SAFETY_MARGIN seconds before TMO,
//                      using sigsetjmp/siglongjmp to unwind out of the
//                      in-progress minmax_ab recursion and keep the best
//                      move found at the last FULLY completed depth.



#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <setjmp.h>
#include <math.h>


#define max(a,b) ((a) > (b) ? (a) : (b))

// access to 2D-dynamic arrays t[N][N] : elt(t,i,j) --> t[i,j]
#define elt(t,i,j) (t)[(i)*(N)+(j)]

// seconds to subtract from TMO so we always have time left to send our move
#define SAFETY_MARGIN 1

// base of the exponential weighting used by estimation() for a window
// that already contains k marks of the same symbol (1 <= k <= M-1)
#define WINDOW_WEIGHT_BASE 4.0

// scales the raw window-score sum into the tanh() normalization below
#define ESTIM_SCALE_DIVISOR 50.0


// type of a configuration state
typedef struct tconf {
    char *mat;     // the 2d grid (NxN) of chars
    double score;
    int i,j;       // the last move (coord of the last updated cell)
} Conf;


/* Functions interface */

void initConf( Conf *c);
void gen_succ( Conf c, char plr , Conf T[] , int *n );
double minmax_ab( Conf conf, char mode , int h , double alpha , double beta );
int terminale( Conf c , int *cout );
double estimation( Conf c , char plr );
void machinejoue( char pl, Conf *c );
int confcmp321(const void *a, const void *b);
int confcmp123(const void *a, const void *b);
void affect( Conf *dest , Conf src );


/* Global variables */

// indice increments to test the 8 directions in a grid
int di[8] = { 0,+1,+1,+1, 0,-1,-1,-1 } ;
int dj[8] = {+1,+1, 0,-1,-1,-1, 0,+1 } ;

// default game parameters
int tmo = 5;  // timeout allowed to the player (now enforced, see machinejoue)
int N = 7;    // grid size ( N x N )
int M = 4;    // length of winning alignment in the 8 directions
int HMAX = 2; // maximum exploration depth

// timeout handling: fired by SIGALRM, caught with sigsetjmp/siglongjmp
volatile sig_atomic_t g_time_up = 0;
sigjmp_buf g_jmpbuf;

void handle_alarm( int sig )
{
    (void) sig;
    g_time_up = 1;
    siglongjmp( g_jmpbuf, 1 );   // abort whatever minmax_ab recursion is in progress
}


/********************************************************/

int main( int argc , char *argv[] )
{

    // socket to connect with the game server
    int client_sock;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_addr_len = sizeof(client_addr);
    char ip_serv[40];
    int port_serv, port_client;

    char buf[100];
    char pl_name[40];

    Conf c;
    int i, j, val;
    double cout;

    char pl;  // the actual player  : 'X' or 'O'
    char adv; // the opponent player: 'O' or 'X'

    if ( argc > 1 ) { // get HMAX from command line parameter
        HMAX = atoi(argv[1]);
    }
    printf("HMAX = %d\n", HMAX);

    // get other param from std input...
    printf("Player name ? : ");
    fgets(pl_name, 40, stdin);
    pl_name[39] = '\0';
    pl_name[ strlen(pl_name)-1] = '\0';  // to discard '\n' from the input

    printf("Server IP addr ? (127.0.0.1) : ");
    fgets(ip_serv, 20 , stdin);
    ip_serv[ strlen(ip_serv)-1 ] = '\0'; // to discard '\n'
    if ( strlen(ip_serv) < 7 )
        strcpy( ip_serv, "127.0.0.1" );

    printf("Server Port Number ? (12345) : ");
    fgets(buf, 20 , stdin);
    if ( strlen(buf) < 2 )
        port_serv = 12345;
    else
        sscanf(buf, " %d", &port_serv);

    printf("Server : < ip = %s , port = %d > \n\n", ip_serv, port_serv);

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port_serv);
    inet_pton(AF_INET, ip_serv, &server_addr.sin_addr);

    // Connect to server ...
    client_sock = socket(AF_INET, SOCK_STREAM, 0);
    connect(client_sock, (struct sockaddr*)&server_addr, sizeof(server_addr));

    // get informations on client socket
    if (getsockname(client_sock, (struct sockaddr *)&client_addr, &client_addr_len) == -1) {
       perror("Erreur lors de la récupération des informations du socket");
       close(client_sock);
       exit(EXIT_FAILURE);
    }
    // client port number
    port_client = ntohs(client_addr.sin_port);
    printf("Client use port number : %d\n", port_client);

    // send player name to server
    send(client_sock, pl_name, strlen(pl_name)+1, 0);
    printf("name sent to server = \"%s\"\n", pl_name);

    // get game parameters from the server :
    // N (gridSize) M(alignmentLength) tmo(timeout allowed for one move) pl(playerType : 'X' or 'O')
    recv(client_sock, buf, sizeof(buf), 0);
    sscanf( buf, " %d %d %d %c", &N, &M, &tmo, &pl );
    printf("param received: N=%d, M=%d, tmo=%d, pl=%c\n", N, M, tmo, pl);

    initConf( &c );

    // initialize random numbers generator
    srand( time(NULL));

    // the first move to start the game is from player 'X' ...
    if ( pl == 'X' ) {
        // if this client is player 'X', then choose its first move, the result conf is c
        machinejoue(pl , &c );

        i = c.i;
        j = c.j;
        if ( i == -1 ) {
            i = 0;
            j = 0;
            elt( c.mat,i,j) = 'X';
        }

        // respond to the server with the first chosen move (i,j) ...
        sprintf(buf, "%d %d\n", i, j);
        send(client_sock, buf, strlen(buf)+1, 0);
        printf("my move : %c at %d %d\n", pl, i, j);

        // the opposing player is 'O'
        adv = 'O';

    }
    else {
        // if this client is player 'O' then just wait the prompt from server ...
        // the opposing player is 'X'
        adv = 'X';
    }

    while (1) {

        // wait the prompt from server (containing also the last opponent player move)
        recv(client_sock, buf, sizeof(buf), 0);
        if ( buf[0] == adv ) {
            sscanf( buf+5, "%d %d", &i, &j );
            printf("received opponent move: %c at %d %d\n", adv, i, j);
        }
        else {
            // gameover
            sscanf( buf+15, " %d", &val);
            printf("received an end_of_game: gameover cost = %d\n", val);
            close( client_sock );
            break;
        }

        elt(c.mat,i,j) = adv;

        // choose a move ...
        machinejoue(pl , &c );

        i = c.i;
        j = c.j;
        if ( i == -1 ) {
            close( client_sock );
            break;
        }

        // respond to the server with the chosen move (i,j) ...
        sprintf(buf, "%d %d\n", i, j);
        send(client_sock, buf, strlen(buf)+1, 0);
        printf("my move : %c at %d %d (cost=%5.2f)\n", pl, i, j, c.score);

    } // end_while (1)

    return 0;

}  // main



/* Functions implementation */


// weight given to a window (M consecutive cells in one of the 4 base
// directions) that already contains k marks of the same symbol and no
// mark of the opposing symbol (0 < k < M). Grows steeply with k because
// a window one move from completing (k = M-1) is far more valuable than
// an almost-empty one.
static double window_weight( int k )
{
    return pow( WINDOW_WEIGHT_BASE, (double) k );
}

// Function for estimating the quality of a configuration 'c'.
// Positive  ==> favorable to 'X'
// Negative  ==> favorable to 'O'
// (same sign convention as terminale()'s cout; 'plr' is the side to move
//  next and is not needed since the score is always expressed X-relative,
//  exactly like the ±1 values terminale() returns)
double estimation( Conf c , char plr )
{
    int i, j, k, s, a, b, ei, ej;
    int cx, co;
    char v;
    double score = 0.0;

    (void) plr;

    for (i = 0; i < N; i++) {
        for (j = 0; j < N; j++) {
            for (k = 0; k < 4; k++) {   // 4 base directions; other 4 are symmetric

                // does a length-M window starting at (i,j) in direction k
                // stay inside the grid ?
                ei = i + (M - 1) * di[k];
                ej = j + (M - 1) * dj[k];
                if ( ei < 0 || ei >= N || ej < 0 || ej >= N )
                    continue;

                cx = 0;
                co = 0;
                a = i;
                b = j;
                for (s = 0; s < M; s++) {
                    v = elt(c.mat, a, b);
                    if ( v == 'X' )
                        cx++;
                    else if ( v == 'O' )
                        co++;
                    a += di[k];
                    b += dj[k];
                }

                if ( cx > 0 && co > 0 )
                    continue;               // dead window: nobody can still win here
                if ( cx > 0 )
                    score += window_weight( cx );
                else if ( co > 0 )
                    score -= window_weight( co );
                // cx == co == 0 : empty window, no contribution
            }
        }
    }

    // normalize strictly into (-1, 1): must never reach the exact ±1 that
    // terminale() returns for a real win, otherwise minmax_ab could
    // confuse an estimate with a proven terminal value.
    return tanh( score / ESTIM_SCALE_DIVISOR ) * 0.99;
}


// check if configuration c is an endgame
int terminale( Conf c , int *cout )
// cout : cost (-1, 0 or +1) of final config c
{
    int i,j,a,b,r,k;
    int matchNul = 1;

    for (i=0; i<N; i++)
        for (j=0; j<N; j++)
            if ( elt(c.mat,i,j) != ' ' ) {
               // check the 4 first directions from cell mat[i][j] ...
               // (the other 4 remaining directions will be checked by symmetry)
               for (k=0; k<4; k++) {
                   a = i+di[k];
                   b = j+dj[k];
                   r = 1;
                   while ( r<M && a<N && a>=0 && b<N && b>=0 )
                   {
                       if ( elt(c.mat,a,b) != elt(c.mat,i,j) )
                           break;
                       else {
                           a += di[k];
                           b += dj[k];
                           r++;
                       }
                   }
                   if ( r== M ) {
                      if (elt(c.mat,i,j) == 'X')
                           c.score = *cout = 1;
                      else
                           c.score = *cout = -1;
                      return 1;
                   }
               } // for k
            }
            else // (i.e.  c.mat[i][j] is ' ' )
                matchNul = 0;
        // end_for j
    //end_for i

    if ( matchNul ) {
       // all cells are occupied and there is no victory for any player, so it is a draw (cost = 0)
       c.score = *cout = 0;
       return 1;
    }

    // there is no victory and there is at least one empty cell ==> c is non-terminal conf
    return 0;
}


// minmax with alpha/beta pruning
// explores at most h levels, starting from config conf
double minmax_ab( Conf conf, char mode , int h , double alpha, double beta )
{
   int n, i, j, cout;
   double score, score2;
   Conf T[N*N];


   // If we have reached the end of the game, we return the score: -1, 0 or +1
   if ( terminale(conf, &cout) )
      return cout;   // cout = -1, 0 or +1

   // if we reach the maximum depth of exploration, we return an estimate in ]-1 , +1[
   if ( h == 0 )
       return estimation( conf , mode );

   // otherwise we continue to descend (recursively) in the tree...
   if ( mode == 'X' ) {

      gen_succ( conf, 'X', T, &n );

      score = alpha;
      for ( i=0; i<n; i++ ) {
          score2 = minmax_ab( T[i], 'O' , h-1 , score , beta );
          if (score2 > score)
              score = score2;
          if (score >= beta) {
              // free T[]...
              for (j=0; j<n; j++)
                  free(T[j].mat);

              return score;   // Beta type pruning
          }
      }
   }
   else  { // i.e. mode == 'O'

      gen_succ( conf, 'O', T , &n );

      score = beta;
      for ( i=0; i<n; i++ ) {
          score2 = minmax_ab( T[i], 'X' , h-1 , alpha , score );
          if (score2 < score)
              score = score2;
          if (score <= alpha) {
              // free T[]...
              for (j=0; j<n; j++)
                  free(T[j].mat);

              return score;   // Alpha type pruning
          }
      }

   } // end [if ( mode == 'X' ) ... else ( mode == 'O' ) ...]

   // free T[]...
   for (j=0; j<n; j++)
        free(T[j].mat);

   return score;

} // end of minmax


// choose a move (c) for player pl, using ITERATIVE DEEPENING:
// re-runs minmax_ab at depth = 1, 2, ..., HMAX, keeping the best move
// found at the last FULLY COMPLETED depth. A SIGALRM, scheduled to fire
// SAFETY_MARGIN seconds before TMO elapses, aborts (via siglongjmp) any
// in-progress depth so we always answer in time; the partial result of
// an interrupted depth is discarded, never committed to 'best'.
//
// the returned conf c contains i=-1 and j=-1 when there is no legal move
// for player pl; otherwise < c.i , c.j > is the new position chosen.
void machinejoue( char pl, Conf *c )
{
    int k, depth, n;
    Conf T[N*N];
    double cout, val;
    Conf best;
    unsigned int budget;

    best.i = -1;
    best.j = -1;
    best.mat = NULL;
    best.score = (pl == 'X') ? -2 : +2;

    // install the alarm handler and start the per-move countdown
    signal( SIGALRM, handle_alarm );
    g_time_up = 0;
    budget = ( (unsigned int) tmo > SAFETY_MARGIN ) ? (unsigned int)(tmo - SAFETY_MARGIN) : 1;
    alarm( budget );

    for ( depth = 1; depth <= HMAX; depth++ ) {

        if ( sigsetjmp( g_jmpbuf, 1 ) != 0 ) {
            // SIGALRM fired while this depth was being explored: its
            // result is incomplete and therefore untrustworthy -> discard
            // it and stop deepening further; 'best' still holds the
            // result of the last depth that finished normally.
            break;
        }

        n = 0;

        // accumulate into a LOCAL candidate for this depth only; the
        // outer 'best' (committed answer) must never be touched until
        // this entire depth has finished exploring every root move --
        // otherwise an interrupt partway through the loop below leaves
        // 'best' holding whichever early candidate (e.g. gen_succ's very
        // first, row-major cell) happened to be ahead at that instant,
        // not the actual best move of a completed search.
        Conf depth_best;
        depth_best.mat = NULL;

        if ( pl == 'O' ) {
            cout = +2;    // +infinity
            gen_succ( *c , 'O' , T , &n );
            for ( k = 0; k < n; k++ ) {
                val = minmax_ab( T[k] , 'X' , depth - 1 , -2 , cout );
                if ( val < cout ) {
                    cout = val;
                    T[k].score = cout;
                    if ( depth_best.mat ) free( depth_best.mat );
                    affect( &depth_best, T[k] );
                }
            }
        }
        else {  // i.e. pl == 'X'
            cout = -2;    // -infinity
            gen_succ( *c , 'X' , T , &n );
            for ( k = 0; k < n; k++ ) {
                val = minmax_ab( T[k] , 'O' , depth - 1 , cout , +2 );
                T[k].score = val;
                if ( val > cout ) {
                    cout = val;
                    if ( depth_best.mat ) free( depth_best.mat );
                    affect( &depth_best, T[k] );
                }
            }
        } // end if pl == 'O' ... else ...

        // this depth finished normally (no siglongjmp happened above):
        // free its successor configs, then commit depth_best as the new
        // outer 'best' -- this is the ONLY place 'best' is ever updated.
        for ( k = 0; k < n; k++ )
            free( T[k].mat );

        if ( depth_best.mat ) {
            if ( best.mat ) free( best.mat );
            best = depth_best;   // ownership transfer, no extra copy/free
        }

        if ( n == 0 )
            break;   // no legal moves at all: nothing more to search
    }

    // cancel any pending alarm (depth loop finished before TMO, or we
    // reached HMAX) so it doesn't fire later and disrupt something else
    alarm( 0 );
    signal( SIGALRM, SIG_IGN );

    if ( best.mat ) {
        affect( c, best );
        c->score = best.score;
        free( best.mat );
    }
    else {
        c->i = -1;
        c->j = -1;
    }

} // end machinejoue


void initConf( Conf *c)
{
    int i,j;

    c->mat = malloc( N*N * sizeof(char) );
    for (i=0; i<N; i++) {
        for (j=0; j<N; j++) {
           //c->mat[i][j] = ' ';
           elt(c->mat,i,j) = ' ';
        }
    }
    c->score = 0;
    c->i = -1;
    c->j = -1;
}


void gen_succ( Conf c, char plr , Conf T[] , int *n )
{
    int i,j;
    Conf d;

    *n = 0;

    affect(&d,c);
    for (i=0; i<N; i++)
        for (j=0; j<N; j++)
            if ( elt(c.mat,i,j) == ' ' ) {
                elt(d.mat,i,j) = plr;

                affect(&(T[ *n ]) , d);

                T[ *n ].i = i;
                T[ *n ].j = j;
                (*n)++;

                free( d.mat );
                affect(&d,c);
            }

}  // end gen_succ


/* Comparison functions used with qsort     */
// 'a' and 'b' are configurations
int confcmp123(const void *a, const void *b)        // ascending order
{
    double x = ((Conf *)a)->score, y = ((Conf *)b)->score;
    if ( x < y )
        return -1;
    if ( x == y )
        return 0;
    return 1;
}  // end confcmp123


int confcmp321(const void *a, const void *b)        // descending order
{
    double x = ((Conf *)a)->score, y = ((Conf *)b)->score;
    if ( x < y )
        return 1;
    if ( x == y )
        return 0;
    return -1;
}  // end confcmp321


// Conf assignment : dest <-- src
void affect( Conf *dest , Conf src )
{
    int i,j;

    dest->mat = malloc( N*N * sizeof(char) );
    for (i=0; i<N; i++)
        for (j=0; j<N; j++)
            elt(dest->mat,i,j) = elt(src.mat,i,j);
    dest->score = src.score;
    dest->i = src.i;
    dest->j = src.j;
}

