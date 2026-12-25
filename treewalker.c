#include <assert.h>
#include <complex.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/limits.h>
#include <math.h>
#include <readline/chardefs.h>
#include <readline/history.h>
#include <readline/readline.h>
#include <readline/rltypedefs.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// bumper allocator
#define REIGON_INIT_SIZE 1024 * 1024 * 8
typedef struct {
  char *data;
  size_t size;
  size_t used;
} Region;
void region_init(Region *region, size_t size) {
  region->data = calloc(1, size);
  if (region->data == NULL)
    return;
  region->size = REIGON_INIT_SIZE;
  region->used = 0;
}
void *region_alloc(size_t size, Region *region) {
  if (region == NULL)
    return calloc(1, size);
  if (region->data == NULL)
    return NULL;
  if (region->used + size > region->size)
    return NULL;
  // default alignment 8;
  void *ptr = region->data + region->used;
  size_t pad = (unsigned long)ptr % 8 == 0 ? 0 : 8 - (unsigned long)ptr % 8;
  region->used += size + pad;
  memset(ptr + pad, 0, size);
  return ptr + pad;
};
void *region_realloc(void *orig, size_t orig_size, size_t size,
                     Region *region) {
  void *res = region_alloc(size, region);
  if (orig == NULL) {
    return res;
  }
  memcpy(res, orig, orig_size);
  return res;
};
void region_free(Region *region) {
  free(region->data);
  region->used = 0;
}

typedef struct {
  Region *workarea;
  Region *bytes;
  Region *throwaway;
  Region *function;
} Memory;

// string view
typedef struct {
  char *cstr;
  size_t len;
} String;
String String_cstr(char *cstr) {
  return (String){.cstr = cstr, .len = strlen(cstr)};
}
void String_print(String str) { printf("%.*s", (int)str.len, str.cstr); }
String String_concat(String a, String b, Memory *mem) {
  char *buffer = region_alloc(a.len + b.len + 1, mem->bytes);
  if (buffer == NULL) {
    return (String){.cstr = buffer, .len = 0};
  }
  memcpy(buffer, a.cstr, a.len);
  memcpy(buffer + a.len, b.cstr, b.len);
  return (String){.cstr = buffer, .len = a.len + b.len};
}
int String_equal(String a, String b) {
  if (a.len != b.len)
    return 0;
  return strncmp(a.cstr, b.cstr, a.len) == 0;
}
int String_cmp(String a, String b) {
  int min_strlen = (int)(a.len < b.len ? a.len : b.len);
  int res = strncmp(a.cstr, b.cstr, (size_t)min_strlen);
  if (res == 0) {
    return (int)(a.len - b.len);
  } else {
    return res;
  }
}

#define STRING_PLUG(x) (int)(x).len, (x).cstr

// tokenizer
typedef struct Token Token;
typedef enum {
  TOKEN_NIL,
  TOKEN_INT,
  TOKEN_STR,
  TOKEN_FLOAT,
  TOKEN_OPERATOR,
  TOKEN_IDENTIFIER,
  TOKEN_PAREN,

  // print and local statement
  TOKEN_PRINT,
  TOKEN_LOCAL,

  TOKEN_LCURLY,
  TOKEN_RCURLY,

  // if statement
  TOKEN_IF,
  TOKEN_ELSE,

  // while loop
  TOKEN_WHILE,
  TOKEN_BREAK,
  TOKEN_CONTINUE,
  // NOTE: break and continue not implemented

  // function & return
  TOKEN_FUNC,
  TOKEN_RETURN,

  TOKEN_CNT,
} Token_Type;
struct Token {
  Token_Type toktyp;
  int64_t ival;
  double fval;
  String str;
  Token *next;
};
int isoperator(char c) {
  if (c == '+' || c == '-' || c == '*' || c == '/' || c == '=' || c == '>' ||
      c == '<' || c == '!' || c == ',' || c == '?' || c == ':' || c == ';')
    return 1;
  return 0;
}
const char *TOKEN_tocstr(Token_Type toktyp) {
  switch (toktyp) {
  case TOKEN_INT:
    return "TOKEN_INT";
    break;
  case TOKEN_STR:
    return "TOKEN_STR";
    break;
  case TOKEN_FLOAT:
    return "TOKEN_FLOAT";
    break;
  case TOKEN_OPERATOR:
    return "TOKEN_OPERATOR";
    break;
  case TOKEN_IDENTIFIER:
    return "TOKEN_IDENTIFIER";
    break;
  case TOKEN_PAREN:
    return "TOKEN_PAREN";
    break;
  case TOKEN_PRINT:
    return "TOKEN_PRINT";
    break;
  case TOKEN_LOCAL:
    return "TOKEN_LOCAL";
    break;
  case TOKEN_LCURLY:
    return "TOKEN_LCURLY";
    break;
  case TOKEN_RCURLY:
    return "TOKEN_RCURLY";
    break;
  case TOKEN_IF:
    return "TOKEN_IF";
    break;
  case TOKEN_ELSE:
    return "TOKEN_ELSE";
    break;
  case TOKEN_RETURN:
    return "TOKEN_RETURN";
    break;
  case TOKEN_FUNC:
    return "TOKEN_FUNC";
    break;
  }
  return "TOKEN_UNKNOWN";
}
Token *tokenize(char *str, Memory *mem) {
  Token *root = region_alloc(sizeof(Token), mem->workarea);
  Token *cur_tok = root;
  while (*str) {
    Token *tok = region_alloc(sizeof(Token), mem->workarea);
    if (isspace(*str)) {
      str++;
      continue;
    }

    char *current = str;

    // match number
    char *dot = {0};
    if (isdigit(*current)) {
      while (*current) {
        current++;
        if (*current == '.') {
          dot = current;
          current++;
          if (!isdigit(*current)) {
            printf("[TOKENIZATION ERROR]: float malformed\n");
            return NULL;
          }
        }
        if (!isdigit(*current)) {
          break;
        }
      }
      // printf("%.*s\n", current - str, str);
      tok->str = (String){.cstr = str, .len = (unsigned long)(current - str)};
      if (dot) {
        tok->fval = atof(str);
        tok->toktyp = TOKEN_FLOAT;
      } else {
        tok->ival = atoll(str);
        tok->fval = (double)tok->ival;
        tok->toktyp = TOKEN_INT;
      }
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }

    //

    // match string literal
    if (*current == '"') {
      while (*current) {
        current++;
        if (*current == '"') {
          break;
        }
      }
      if (*current == 0) {
        printf("[TOKENIZATION ERROR]: quote not closing\n");
        return NULL;
      }
      current++; // skip right quotation
      tok->str =
          (String){.cstr = str + 1, .len = (unsigned long)(current - str - 2)};
      // printf("%.*s\n", current - str, str);
      tok->toktyp = TOKEN_STR;
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }

    // match {
    if (*current == '{') {
      current++; // skip one character
      tok->str = (String){.cstr = str, .len = (unsigned long)(current - str)};
      // printf("%.*s\n", current - str, str);
      tok->toktyp = TOKEN_LCURLY;
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }
    // match }
    if (*current == '}') {
      current++; // skip one character
      tok->str = (String){.cstr = str, .len = (unsigned long)(current - str)};
      // printf("%.*s\n", current - str, str);
      tok->toktyp = TOKEN_RCURLY;
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }

    // match operator
    if (isoperator(*current)) {
      current++; // skip one character
      if (current != NULL && isoperator(*current)) {
        if (strncmp(str, "++", 2) == 0) {
          current++;
        } else if (strncmp(str, "--", 2) == 0) {
          current++;
        } else if (strncmp(str, "==", 2) == 0) {

          current++;
        } else if (strncmp(str, "!=", 2) == 0) {

          current++;
        } else if (strncmp(str, "!=", 2) == 0) {

          current++;
        } else if (strncmp(str, "<=", 2) == 0) {

          current++;
        } else if (strncmp(str, ">=", 2) == 0) {

          current++;
        }
      }
      tok->str = (String){.cstr = str, .len = (unsigned long)(current - str)};
      // printf("%.*s\n", current - str, str);
      tok->toktyp = TOKEN_OPERATOR;
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }

    // match ()
    if (*current == '(' || *current == ')') {
      current++; // skip one character
      tok->str = (String){.cstr = str, .len = (unsigned long)(current - str)};
      // printf("%.*s\n", current - str, str);
      tok->toktyp = TOKEN_PAREN;
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }

    // match identifier (start with an word)
    if ((*current >= 'a' && *current <= 'z') ||
        (*current >= 'A' && *current <= 'Z')) {
      while (*current) {
        current++;
        if ((ispunct(*current) && *current != '_') || isspace(*current) ||
            *current == 0)
          break;
      }
      tok->str = (String){.cstr = str, .len = (unsigned long)(current - str)};
      tok->toktyp = TOKEN_IDENTIFIER;
      if (String_cmp(tok->str, (String){.cstr = "print", .len = 5}) == 0)
        tok->toktyp = TOKEN_PRINT;
      if (String_cmp(tok->str, (String){.cstr = "local", .len = 5}) == 0)
        tok->toktyp = TOKEN_LOCAL;
      if (String_cmp(tok->str, (String){.cstr = "or", .len = 2}) == 0)
        tok->toktyp = TOKEN_OPERATOR;
      if (String_cmp(tok->str, (String){.cstr = "and", .len = 3}) == 0)
        tok->toktyp = TOKEN_OPERATOR;
      if (String_cmp(tok->str, (String){.cstr = "if", .len = 2}) == 0)
        tok->toktyp = TOKEN_IF;
      if (String_cmp(tok->str, (String){.cstr = "else", .len = 4}) == 0)
        tok->toktyp = TOKEN_ELSE;
      if (String_cmp(tok->str, (String){.cstr = "while", .len = 5}) == 0)
        tok->toktyp = TOKEN_WHILE;
      if (String_cmp(tok->str, (String){.cstr = "break", .len = 5}) == 0)
        tok->toktyp = TOKEN_BREAK;
      if (String_cmp(tok->str, (String){.cstr = "continue", .len = 8}) == 0)
        tok->toktyp = TOKEN_CONTINUE;
      if (String_cmp(tok->str, (String){.cstr = "return", .len = 6}) == 0)
        tok->toktyp = TOKEN_RETURN;
      if (String_cmp(tok->str, (String){.cstr = "func", .len = 4}) == 0)
        tok->toktyp = TOKEN_FUNC;
      cur_tok->next = tok;
      cur_tok = cur_tok->next;
      str += current - str;
      continue;
    }
    printf("[TOKENIZATION ERROR]: unknown token: \"%s\"\n", str);
    return NULL;
  }
  return root->next;
}
void Token_print(Token *root) {
  if (root == NULL) {
    return;
  }
  String_print(root->str);
  printf(" -> %s\n", TOKEN_tocstr(root->toktyp));
  Token_print(root->next);
}

// abstract syntax tree
typedef struct Node Node;
typedef enum {
  NODE_NIL,
  NODE_INT,
  NODE_FLOAT,
  NODE_STR,
  NODE_IDENTIFIER,
  // binary operator
  NODE_ADD, // sometimes unary
  NODE_SUB, // sometimes unary
  NODE_DIV,
  NODE_MUL,
  NODE_ASSIGN,
  NODE_COMMA,

  NODE_EQ,
  NODE_GT,
  NODE_LT,
  NODE_NEQ,
  NODE_GEQ,
  NODE_LEQ,

  // unary operator
  NODE_NOT,

  // ternery operator
  NODE_QM,
  NODE_COLON,

  // parentheses
  NODE_LPAREN,
  NODE_RPAREN,

  // semicolon
  NODE_SEMICOLON,

  // logical operator
  NODE_AND,
  NODE_OR,

  // self inc/dec
  NODE_INCREMENT,
  NODE_DECREMENT,

  // function call
  NODE_CALL,

  // function & return
  NODE_FUNC,
  NODE_RETURN,
  NODE_CNT,
} Node_Type;
struct Node {
  Node_Type ndtyp;
  Token *token;
  Node *lhs;
  Node *rhs;
};
Node *Node_token(Token *token, Memory *mem) {
  if (token == NULL) {
    return NULL;
  }
  Node *node = region_alloc(sizeof(Node), mem->workarea);
  char *buffer = region_alloc(token->str.len + 1, mem->bytes);
  memcpy(buffer, token->str.cstr, token->str.len);
  token->str.cstr = buffer;

  node->token = token;
  switch (token->toktyp) {
  case TOKEN_INT:
    node->ndtyp = NODE_INT;
    break;
  case TOKEN_FLOAT:
    node->ndtyp = NODE_FLOAT;
    break;
  case TOKEN_STR:
    node->ndtyp = NODE_STR;
    break;
  case TOKEN_IDENTIFIER:
    node->ndtyp = NODE_IDENTIFIER;
    break;
  case TOKEN_OPERATOR:
    if (String_equal(token->str, (String){.cstr = "+", .len = 1}))
      node->ndtyp = NODE_ADD;
    if (String_equal(token->str, (String){.cstr = "-", .len = 1}))
      node->ndtyp = NODE_SUB;
    if (String_equal(token->str, (String){.cstr = "*", .len = 1}))
      node->ndtyp = NODE_MUL;
    if (String_equal(token->str, (String){.cstr = "/", .len = 1}))
      node->ndtyp = NODE_DIV;
    if (String_equal(token->str, (String){.cstr = "=", .len = 1}))
      node->ndtyp = NODE_ASSIGN;
    if (String_equal(token->str, (String){.cstr = ",", .len = 1}))
      node->ndtyp = NODE_COMMA;
    if (String_equal(token->str, (String){.cstr = "==", .len = 2}))
      node->ndtyp = NODE_EQ;
    if (String_equal(token->str, (String){.cstr = ">", .len = 1}))
      node->ndtyp = NODE_GT;
    if (String_equal(token->str, (String){.cstr = "<", .len = 1}))
      node->ndtyp = NODE_LT;
    if (String_equal(token->str, (String){.cstr = "!", .len = 1}))
      node->ndtyp = NODE_NOT;
    if (String_equal(token->str, (String){.cstr = "!=", .len = 2}))
      node->ndtyp = NODE_NEQ;
    if (String_equal(token->str, (String){.cstr = ">=", .len = 2}))
      node->ndtyp = NODE_GEQ;
    if (String_equal(token->str, (String){.cstr = "<=", .len = 2}))
      node->ndtyp = NODE_LEQ;
    if (String_equal(token->str, (String){.cstr = "?", .len = 1}))
      node->ndtyp = NODE_QM;
    if (String_equal(token->str, (String){.cstr = ":", .len = 1}))
      node->ndtyp = NODE_COLON;
    if (String_equal(token->str, (String){.cstr = ";", .len = 1}))
      node->ndtyp = NODE_SEMICOLON;
    if (String_equal(token->str, (String){.cstr = "and", .len = 3}))
      node->ndtyp = NODE_AND;
    if (String_equal(token->str, (String){.cstr = "or", .len = 2}))
      node->ndtyp = NODE_OR;
    if (String_equal(token->str, (String){.cstr = "++", .len = 2}))
      node->ndtyp = NODE_INCREMENT;
    if (String_equal(token->str, (String){.cstr = "--", .len = 2}))
      node->ndtyp = NODE_DECREMENT;
    break;
  case TOKEN_PAREN:
    if (strncmp(token->str.cstr, "(", token->str.len) == 0)
      node->ndtyp = NODE_LPAREN;
    if (strncmp(token->str.cstr, ")", token->str.len) == 0)
      node->ndtyp = NODE_RPAREN;
    break;
  }
  return node;
}
const char *Node_tocstr(Node *node) {
  switch (node->ndtyp) {
  case NODE_NIL:
    return "NODE_NIL";
    break;
  case NODE_INT:
    return "NODE_INT";
    break;
  case NODE_FLOAT:
    return "NODE_FLOAT";
    break;
  case NODE_STR:
    return "NODE_STR";
    break;
  case NODE_IDENTIFIER:
    return "NODE_IDENTIFIER";
    break;
  case NODE_ADD:
    return "NODE_ADD";
    break;
  case NODE_SUB:
    return "NODE_SUB";
    break;
  case NODE_DIV:
    return "NODE_DIV";
    break;
  case NODE_MUL:
    return "NODE_MUL";
    break;
  case NODE_ASSIGN:
    return "NODE_ASSIGN";
    break;
  case NODE_COMMA:
    return "NODE_COMMA";
    break;
  case NODE_EQ:
    return "NODE_EQ";
    break;
  case NODE_GT:
    return "NODE_GT";
    break;
  case NODE_LT:
    return "NODE_LT";
    break;
  case NODE_NOT:
    return "NODE_NOT";
    break;
  case NODE_NEQ:
    return "NODE_NEQ";
    break;
  case NODE_GEQ:
    return "NODE_GEQ";
    break;
  case NODE_LEQ:
    return "NODE_LEQ";
    break;
  case NODE_QM:
    return "NODE_QM";
    break;
  case NODE_COLON:
    return "NODE_COLON";
    break;
  case NODE_AND:
    return "NODE_AND";
    break;
  case NODE_OR:
    return "NODE_OR";
    break;
  case NODE_INCREMENT:
    return "NODE_INCREMENT";
    break;
  case NODE_DECREMENT:
    return "NODE_DECREMENT";
    break;
  case NODE_CALL:
    return "NODE_CALL";
    break;
  case NODE_RETURN:
    return "NODE_RETURN";
    break;
  case NODE_FUNC:
    return "NODE_FUNC";
    break;

  case NODE_RPAREN:
  case NODE_LPAREN:
    break;
  }
  return NULL;
}
typedef struct {
  int lhs;
  int rhs;
} Bind;
Bind Node_bindpw(Node *node) {
  switch (node->ndtyp) {
  case NODE_ADD:
  case NODE_SUB:
    return (Bind){.lhs = 17, .rhs = 18};
    break;
  case NODE_MUL:
  case NODE_DIV:
    return (Bind){.lhs = 19, .rhs = 20};
    break;
  case NODE_ASSIGN:
    return (Bind){
        .lhs = 4,
        .rhs = 3}; // this should be right associative in order to group expr on
                   // the lhs which means weaker binding power on lhs
  case NODE_COMMA:
    return (Bind){.lhs = 1, .rhs = 2};
  case NODE_GEQ:
  case NODE_LEQ:
  case NODE_GT:
  case NODE_LT:
    return (Bind){.lhs = 13, .rhs = 14};
  case NODE_EQ:
  case NODE_NEQ:
    return (Bind){.lhs = 11, .rhs = 12};
  case NODE_QM:
    return (Bind){
        .lhs = 6,
        .rhs =
            5}; // ternery is also right associative. put bunch of same operator
                // together, and check which associative would not be invalid
  case NODE_COLON:
    return (Bind){.lhs = 6, .rhs = 5};
  case NODE_OR:
    return (Bind){.lhs = 7, .rhs = 8};
  case NODE_AND:
    return (Bind){.lhs = 9, .rhs = 10};
  }
  return (Bind){.lhs = 0, .rhs = 0};
}
void Node_print(Node *root, int depth) {
  if (root == NULL)
    return;
  printf("|%*s|%.*s\n", depth, " ", (int)root->token->str.len,
         root->token->str.cstr);
  Node_print(root->lhs, depth + 1);
  Node_print(root->rhs, depth + 1);
}
void Node_print_detail(Node *root, int depth) {
  if (root == NULL)
    return;
  printf("|%*s|%.*s -> %s\n", depth, " ", (int)root->token->str.len,
         root->token->str.cstr, Node_tocstr(root));
  Node_print_detail(root->lhs, depth + 1);
  Node_print_detail(root->rhs, depth + 1);
}
Node *pratt_parsing(Token **tokroot, Memory *mem, int min_bp) {
  if (*tokroot == NULL) {
    printf("[PARSING ERROR]: value expected, get NULL\n");
    return NULL;
  }
  Node *lhs = Node_token(*tokroot, mem);
  if (lhs->ndtyp == NODE_INT || lhs->ndtyp == NODE_FLOAT ||
      lhs->ndtyp == NODE_STR || lhs->ndtyp == NODE_IDENTIFIER) {
    // consume its token if it's a value
    *tokroot = (*tokroot)->next;
  } else if (lhs->ndtyp == NODE_LPAREN) {
    // consume ( token
    *tokroot = (*tokroot)->next;
    lhs = pratt_parsing(tokroot, mem, 0);
    if (lhs == NULL) {
      printf("[PARSING ERROR]: expr expected in parenthese, get NULL\n");
      return NULL;
    }
    Node *rparen = Node_token(*tokroot, mem);
    if (rparen == NULL) {
      printf("[PARSING ERROR]: ) expected, get NULL\n");
      return NULL;
    } else if (rparen->ndtyp != NODE_RPAREN) {
      printf("[PARSING ERROR]: ) expected, get \"%.*s\"\n",
             (int)rparen->token->str.len, rparen->token->str.cstr);
      return NULL;
    }
    *tokroot = (*tokroot)->next; // consume ) token
  } else if (lhs->ndtyp == NODE_ADD || lhs->ndtyp == NODE_SUB ||
             lhs->ndtyp == NODE_NOT || lhs->ndtyp == NODE_INCREMENT ||
             lhs->ndtyp == NODE_DECREMENT) {
    // get an operator when there should be a value, it might be unary operator
    *tokroot = (*tokroot)->next; // consume prefix token
                                 // special case if nested prefix
    Node *tmp = lhs;
    // consume all prefix
    if (*tokroot == NULL) {
      printf("[PARSING ERROR]: expr expected after operator, get NULL\n");
      return NULL;
    }
    while (strncmp((*tokroot)->str.cstr, "+", (*tokroot)->str.len) == 0 ||
           strncmp((*tokroot)->str.cstr, "-", (*tokroot)->str.len) == 0 ||
           strncmp((*tokroot)->str.cstr, "!", (*tokroot)->str.len) == 0 ||
           strncmp((*tokroot)->str.cstr, "++", (*tokroot)->str.len) == 0 ||
           strncmp((*tokroot)->str.cstr, "--", (*tokroot)->str.len) == 0) {
      Node *node = Node_token(*tokroot, mem);
      tmp->rhs = node;
      tmp = tmp->rhs;
      *tokroot = (*tokroot)->next;
    }
    if ((*tokroot)->toktyp == TOKEN_FLOAT || (*tokroot)->toktyp == TOKEN_INT ||
        (*tokroot)->toktyp == TOKEN_STR ||
        (*tokroot)->toktyp == TOKEN_IDENTIFIER) {
      tmp->rhs = Node_token(*tokroot, mem);
      *tokroot = (*tokroot)->next;
    } else if ((*tokroot)->toktyp == TOKEN_PAREN &&
               strncmp((*tokroot)->str.cstr, "(", (*tokroot)->str.len) == 0) {
      *tokroot = (*tokroot)->next;
      tmp->rhs = pratt_parsing(tokroot, mem, 0);
      if (tmp->rhs == NULL) {
        printf("[PARSING ERROR]: expr expected in parenthese, get NULL\n");
        return NULL;
      }
      if (*tokroot == NULL) {
        printf("[PARSING ERROR]: ) expected, get NULL\n");
        return NULL;
      }
      Node *rparen = Node_token(*tokroot, mem);
      if (rparen->ndtyp != NODE_RPAREN) {
        printf("[PARSING ERROR]: ) expected, get \"%.*s\"\n",
               (int)rparen->token->str.len, rparen->token->str.cstr);
        return NULL;
      }
      *tokroot = (*tokroot)->next; // consume ) token
    }
    //
  } else {
    printf("[PARSING ERROR]: value expected, get \"%.*s\"\n",
           (int)lhs->token->str.len, lhs->token->str.cstr);
    return NULL;
  }
  while (*tokroot != NULL) {
    //
    Node *operator = Node_token(*tokroot, mem);
    if (operator->ndtyp == NODE_SEMICOLON) {
      break;
    }
    if (operator->ndtyp == NODE_RPAREN) {
      break;
    }
    if (String_cmp(operator->token->str, (String){.cstr = "{", .len = 1}) ==
        0) {
      break;
    }
    if (operator->ndtyp == NODE_INCREMENT ||
        operator->ndtyp == NODE_DECREMENT) {
      operator->lhs = lhs;

      lhs = operator;
      *tokroot = (*tokroot)->next;
      continue;
    }
    if (String_cmp(operator->token->str, (String){.cstr = "(", .len = 1}) ==
        0) {
      Node *call_node = region_alloc(sizeof(Node), mem->workarea);
      call_node->token = region_alloc(sizeof(Token), mem->workarea);
      call_node->token->str = (String){.cstr = "FUNC CALL()", .len = 11};
      call_node->ndtyp = NODE_CALL;
      call_node->lhs = lhs;
      if ((*tokroot)->next != NULL &&
          strncmp((*tokroot)->next->str.cstr, ")", (*tokroot)->str.len) == 0) {
        *tokroot = (*tokroot)->next;
        *tokroot = (*tokroot)->next;
        lhs = call_node;
        continue;
      }
      call_node->rhs = pratt_parsing(tokroot, mem, 0);
      if (call_node->rhs == NULL) {
        printf("[PARSING ERROR]: function call parsing error\n");
        return NULL;
      }
      lhs = call_node;
      continue;
    }
    if (operator->token->toktyp == TOKEN_OPERATOR) {
    } else {
      printf("[PARSING ERROR]: operator expected, get \"%.*s\"\n",
             (int)operator->token->str.len, operator->token->str.cstr);
      return NULL;
    }
    int l_bp = Node_bindpw(operator).lhs;
    int r_bp = Node_bindpw(operator).rhs;
    if (l_bp < min_bp) {
      return lhs;
    }
    // consume the operator
    *tokroot = (*tokroot)->next;
    operator->rhs = pratt_parsing(tokroot, mem, r_bp);
    if (operator->rhs == NULL) {
      printf("[PARSING ERROR]: expr expected, get NULL\n");
      return NULL;
    }
    operator->lhs = lhs;
    lhs = operator;
    //
  }

  return lhs;
}

// hashmap
unsigned long hash(String str) {
  unsigned long hash = 5381;
  unsigned long c;

  for (size_t i = 0; i < str.len; i++) {
    c = (unsigned long)*(str.cstr++);
    hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
  }
  return hash;
}
#define HASH_MAP_BUCKET_SIZE 1024 * 8
typedef enum {
  VAR_TYPE_INT,
  VAR_TYPE_FLOAT,
  VAR_TYPE_STR,
  VAR_TYPE_FUNC,
  VAR_TYPE_CNT
} Var_Type;
typedef struct {
  String var;
  int occupied;
  Node_Type ndtyp;
  Token_Type toktyp;
  int64_t ival;
  double fval;
  String str;
} Var_Mapping;
typedef struct {
  Var_Mapping *items;
  size_t used;
  size_t size;
} Hashmap;
void Hashmap_init(Hashmap *hm) {
  if (hm == NULL)
    return;
  else
    hm->items = calloc(1, sizeof(Var_Mapping) * HASH_MAP_BUCKET_SIZE);
  hm->used = 0;
  hm->size = HASH_MAP_BUCKET_SIZE;
}
int Hashmap_append(Hashmap *hm, String var, Node val) {
  if (hm == NULL) {
    printf("[HASHMAP ERROR]: hashmap is NULL\n");
    return -1;
  }
  unsigned long idx = hash(var) % hm->size;
  for (size_t i = 0; i < hm->size && hm->items[idx].occupied; i++) {
    if (String_equal(hm->items[idx].var, var)) {
      hm->items[idx].ndtyp = val.ndtyp;
      hm->items[idx].toktyp = val.token->toktyp;
      hm->items[idx].ival = val.token->ival;
      hm->items[idx].fval = val.token->fval;
      hm->items[idx].str = val.token->str;
      hm->items[idx].var = var;
      hm->items[idx].occupied = 1;
      return (int)idx;
    }
    idx = (idx + 1) % hm->size;
  }
  if (hm->used >= HASH_MAP_BUCKET_SIZE / 2) {
    printf("[HASHMAP ERROR]: hashmap full for variable %.*s\n", (int)var.len,
           var.cstr);
    return -1;
  }
  hm->items[idx].ndtyp = val.ndtyp;
  hm->items[idx].toktyp = val.token->toktyp;
  hm->items[idx].ival = val.token->ival;
  hm->items[idx].fval = val.token->fval;
  hm->items[idx].str = val.token->str;
  hm->items[idx].var = var;
  hm->items[idx].occupied = 1;
  hm->used++;
  return (int)idx;
}
Node *Hashmap_find(Hashmap *hm, Memory *mem, String var) {
  if (hm == NULL) {
    printf("[HASHMAP ERROR]: hashmap is NULL\n");
    return NULL;
  }
  unsigned long idx = hash(var) % hm->size;
  for (size_t i = 0; i < hm->size && hm->items[idx].occupied; i++) {
    if (String_equal(hm->items[idx].var, var)) {
      Node *node = region_alloc(sizeof(Node), mem->throwaway);
      node->token = region_alloc(sizeof(Token), mem->throwaway);
      node->ndtyp = hm->items[idx].ndtyp;
      node->token->toktyp = hm->items[idx].toktyp;
      node->token->ival = hm->items[idx].ival;
      node->token->fval = hm->items[idx].fval;
      node->token->str = hm->items[idx].str;
      // return &hm->items[idx].typ_n_val;
      return node;
    }
    idx = (idx + 1L) % hm->size;
  }
  // printf("[HASHMAP ERROR]: variable %.*s not found\n", (int)var.len,
  // var.cstr);
  return NULL;
}
typedef struct FnHashmap FnHashmap;
typedef struct {
  Hashmap *data;
  FnHashmap *fnhashmap;
  size_t used;
  size_t size;
} hm_stack;
#define hm_stack_push(xs, x)                                                   \
  do {                                                                         \
    if ((xs).used >= (xs).size) {                                              \
      if ((xs).size == 0)                                                      \
        (xs).size = 2;                                                         \
      else                                                                     \
        (xs).size *= 2;                                                        \
      (xs).data = realloc((xs).data, sizeof(*((xs).data)) * (xs).size);        \
    }                                                                          \
    (xs).data[(xs).used++] = (x);                                              \
  } while (0)
#define hm_stack_pop(xs) (assert((xs).used > 0), &((xs).data[--((xs).used)]))
#define hm_stack_last(xs) (assert((xs).used > 0), &((xs).data[(xs).used - 1]))
#define hm_stack_first(xs) (assert((xs).used > 0), &((xs).data[0]))

typedef struct {
  Node *data;
  size_t used;
  size_t size;
} Node_Arg_List;
void Arg_List_push(Node_Arg_List *list, Node *arg, Memory *mem) {
  if (list->used >= list->size) {
    if (list->size == 0)
      list->size = 4;
    else
      list->size *= 2;
    list->data =
        region_realloc(list->data, sizeof(list->data[0]) * list->used,
                       sizeof(list->data[0]) * list->size, mem->throwaway);
  }
  list->data[list->used++] = *arg;
}
void Arg_Node_traverse(Node *root, Node_Arg_List *list, Memory *mem) {
  if (root == NULL) {
    return;
  }
  if (root->ndtyp == NODE_IDENTIFIER || root->ndtyp == NODE_INT ||
      root->ndtyp == NODE_FLOAT || root->ndtyp == NODE_STR) {
    // printf("%.*s\n", STRING_PLUG(root->token->str));
    Arg_List_push(list, root, mem);
  }
  Arg_Node_traverse(root->lhs, list, mem);
  Arg_Node_traverse(root->rhs, list, mem);
}
typedef struct Stmt Stmt;
typedef struct Stmts Stmts;
typedef enum {
  STMT_NIL,
  STMT_EXPR,
  STMT_PRINT,
  STMT_LOCAL,
  STMT_BLOCK,
  STMT_IF,
  STMT_WHILE,
  STMT_RETURN,
  STMT_FUNC,
  STMT_TYPE_CNT,
} Stmt_Type;

struct Stmts {
  Stmt *data;
  size_t size;
  size_t used;
};
struct Stmt {
  Stmt_Type stmt_type;
  Node *expr;      // expression statement
  Stmts *stmts;    // block statement
  Node *ifcond;    // if condition and it's an expression
  Stmt *ifstmt;    // if statement
  Stmt *elsestmt;  // else statement
  Node *whilecond; // while condition
  Stmt *whilestmt; // for statement
  Node *fn_name_n_arg;
  Stmt *fn_body;
};
Stmt *FnHashmap_find(FnHashmap *hm, Memory *mem, String fn_name);
Node *Stmt_interpret(Stmt *stmt, Memory *mem, hm_stack *var_stack, int depth);

Node *Node_eval(Node *root, Memory *mem, hm_stack *var_stack) {
  Node *node = region_alloc(sizeof(Node), mem->throwaway);
  node->token = region_alloc(sizeof(Token), mem->throwaway);
  if (root == NULL) {
    node->ndtyp = NODE_NIL;
    return node;
  }
  switch (root->ndtyp) {
  case NODE_QM: {
    if (root->rhs->ndtyp != NODE_COLON) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    Node *cond = Node_eval(root->lhs, mem, var_stack);
    return cond->token->fval || cond->ndtyp == NODE_STR
               ? Node_eval(root->rhs->lhs, mem, var_stack)
               : Node_eval(root->rhs->rhs, mem, var_stack);
  } break;
  case NODE_AND: {
    if ((root->lhs == NULL) || (root->rhs == NULL)) {
      printf("[NODE EVAL ERROR]: AND operator with "
             "nil rhs or lhs");
      return node;
    }
    node->ndtyp = NODE_INT;
    Node *lhs = Node_eval(root->lhs, mem, var_stack);
    Node *rhs = Node_eval(root->rhs, mem, var_stack);
    node->token->ival = (lhs->token->fval || lhs->ndtyp == NODE_STR) &&
                        (rhs->token->fval || rhs->ndtyp == NODE_STR);
    node->token->fval = (double)node->token->ival;
    return node;
  } break;
  case NODE_OR: {
    if ((root->lhs == NULL) || (root->rhs == NULL)) {
      printf("[NODE EVAL ERROR]: AND operator with "
             "nil rhs or lhs");
      return node;
    }
    node->ndtyp = NODE_INT;
    Node *lhs = Node_eval(root->lhs, mem, var_stack);
    Node *rhs = Node_eval(root->rhs, mem, var_stack);
    node->token->ival = (lhs->token->fval || lhs->ndtyp == NODE_STR) ||
                        (rhs->token->fval || rhs->ndtyp == NODE_STR);
    node->token->fval = (double)node->token->ival;
    return node;
  } break;

    //
    //
  case NODE_NOT: {
    node->ndtyp = NODE_INT;
    if (root->lhs == NULL) {
      Node *val_node = Node_eval(root->rhs, mem, var_stack);
      if (val_node->ndtyp == NODE_NIL) {
        int64_t ival = !val_node->token->ival;
        node->token->ival = ival;
        node->token->fval = (double)ival;
        return node;
      }
      if (val_node == NULL) {
        node->ndtyp = NODE_NIL;
        return node;
      }
      if (val_node->ndtyp == NODE_INT) {
        int64_t ival = !val_node->token->ival;
        node->token->ival = ival;
        node->token->fval = (double)ival;
        return node;
      } else if (val_node->ndtyp == NODE_FLOAT) {
        double fval = !val_node->token->fval;
        node->token->ival = (int)fval;
        node->token->fval = !fval;
        return node;
      } else if (val_node->ndtyp == NODE_STR) {
        int64_t ival = 0;
        node->token->ival = ival;
        node->token->fval = (double)ival;
        return node;
      }
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_NEQ: {
    node->ndtyp = NODE_INT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->token->ival =
          !String_equal(lhs_node->token->str, rhs_node->token->str);
      node->token->fval = (double)node->token->ival;
      return node;
    }
    if ((lhs_node->ndtyp == NODE_INT || lhs_node->ndtyp == NODE_FLOAT) &&
        (rhs_node->ndtyp == NODE_FLOAT || rhs_node->ndtyp == NODE_INT)) {
      node->token->ival = lhs_node->token->fval != rhs_node->token->fval;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_LEQ: {
    node->ndtyp = NODE_INT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->token->ival =
          String_cmp(lhs_node->token->str, rhs_node->token->str) <= 0;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    if ((lhs_node->ndtyp == NODE_INT || lhs_node->ndtyp == NODE_FLOAT) &&
        (rhs_node->ndtyp == NODE_FLOAT || rhs_node->ndtyp == NODE_INT)) {
      node->token->ival = lhs_node->token->fval <= rhs_node->token->fval;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_LT: {
    node->ndtyp = NODE_INT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->token->ival =
          String_cmp(lhs_node->token->str, rhs_node->token->str) < 0;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    if ((lhs_node->ndtyp == NODE_INT || lhs_node->ndtyp == NODE_FLOAT) &&
        (rhs_node->ndtyp == NODE_FLOAT || rhs_node->ndtyp == NODE_INT)) {
      node->token->ival = lhs_node->token->fval < rhs_node->token->fval;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_GEQ: {
    node->ndtyp = NODE_INT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->token->ival =
          String_cmp(lhs_node->token->str, rhs_node->token->str) >= 0;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    if ((lhs_node->ndtyp == NODE_INT || lhs_node->ndtyp == NODE_FLOAT) &&
        (rhs_node->ndtyp == NODE_FLOAT || rhs_node->ndtyp == NODE_INT)) {
      node->token->ival = lhs_node->token->fval >= rhs_node->token->fval;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_GT: {
    node->ndtyp = NODE_INT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->token->ival =
          String_cmp(lhs_node->token->str, rhs_node->token->str) > 0;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    if ((lhs_node->ndtyp == NODE_INT || lhs_node->ndtyp == NODE_FLOAT) &&
        (rhs_node->ndtyp == NODE_FLOAT || rhs_node->ndtyp == NODE_INT)) {
      node->token->ival = lhs_node->token->fval > rhs_node->token->fval;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_EQ: {
    node->ndtyp = NODE_INT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->token->ival =
          String_equal(lhs_node->token->str, rhs_node->token->str);
      node->token->fval = (double)node->token->ival;
      return node;
    }
    if ((lhs_node->ndtyp == NODE_INT || lhs_node->ndtyp == NODE_FLOAT) &&
        (rhs_node->ndtyp == NODE_FLOAT || rhs_node->ndtyp == NODE_INT)) {
      node->token->ival = lhs_node->token->fval == rhs_node->token->fval;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_INT:
  case NODE_FLOAT:
  case NODE_STR: {
    return root;
  } break;
    //
    //

  case NODE_ADD: {
    node->ndtyp = NODE_FLOAT;
    if (root->lhs == NULL) {
      Node *val_node = Node_eval(root->rhs, mem, var_stack);
      if (val_node == NULL || val_node->ndtyp == NODE_STR) {
        node->ndtyp = NODE_NIL;
        return node;
      }
      double fval = val_node->token->fval;
      node->token->fval = fval;
      if (val_node->ndtyp == NODE_INT) {
        node->ndtyp = NODE_INT;
        int64_t ival = val_node->token->ival;
        node->token->ival = ival;
        return node;
      }
      return node;
    }
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    double lhs = lhs_node->ndtyp == NODE_NIL ? NAN : lhs_node->token->fval;
    double rhs = rhs_node->ndtyp == NODE_NIL ? NAN : rhs_node->token->fval;
    node->token->fval = lhs + rhs;
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR && rhs_node->ndtyp == NODE_STR) {
      node->ndtyp = NODE_STR;
      node->token->str =
          String_concat(lhs_node->token->str, rhs_node->token->str, mem);
      return node;
    }
    if (lhs_node->ndtyp == NODE_INT && rhs_node->ndtyp == NODE_INT) {
      node->ndtyp = NODE_INT;
      node->token->ival = lhs_node->token->ival + rhs_node->token->ival;
      node->token->fval = (double)node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_MUL: {
    node->ndtyp = NODE_FLOAT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    double lhs = lhs_node->ndtyp == NODE_NIL ? NAN : lhs_node->token->fval;
    double rhs = rhs_node->ndtyp == NODE_NIL ? NAN : rhs_node->token->fval;
    node->token->fval = lhs * rhs;
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR || rhs_node->ndtyp == NODE_STR) {
      printf("[EVALUATION ERROR]: string does not "
             "support this "
             "operator\n");
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_INT && rhs_node->ndtyp == NODE_INT) {
      node->ndtyp = NODE_INT;
      node->token->ival = lhs_node->token->ival * rhs_node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_DIV: {
    node->ndtyp = NODE_FLOAT;
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    double lhs = lhs_node->ndtyp == NODE_NIL ? NAN : lhs_node->token->fval;
    double rhs = rhs_node->ndtyp == NODE_NIL ? NAN : rhs_node->token->fval;
    node->token->fval = lhs / rhs;
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR || rhs_node->ndtyp == NODE_STR) {
      printf("[EVALUATION ERROR]: string does not "
             "support this "
             "operator\n");
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_INT && rhs_node->ndtyp == NODE_INT) {
      node->ndtyp = NODE_INT;
      if (rhs_node->token->ival == 0) {
        node->ndtyp = NODE_FLOAT;
        return node;
      }
      node->token->ival = lhs_node->token->ival / rhs_node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_SUB: {
    node->ndtyp = NODE_FLOAT;
    if (root->lhs == NULL) {
      Node *val_node = Node_eval(root->rhs, mem, var_stack);
      if (val_node == NULL || val_node->ndtyp == NODE_STR) {
        node->ndtyp = NODE_NIL;
        return node;
      }
      node->token->fval = -val_node->token->fval;
      if (val_node->ndtyp == NODE_INT) {
        node->ndtyp = NODE_INT;
        int64_t ival = val_node->token->ival;
        node->token->ival = -ival;
        return node;
      }
      return node;
    }
    Node *lhs_node = Node_eval(root->lhs, mem, var_stack);
    Node *rhs_node = Node_eval(root->rhs, mem, var_stack);
    double lhs = lhs_node->ndtyp == NODE_NIL ? NAN : lhs_node->token->fval;
    double rhs = rhs_node->ndtyp == NODE_NIL ? NAN : rhs_node->token->fval;
    node->token->fval = lhs - rhs;
    if (lhs_node->ndtyp == NODE_NIL || rhs_node->ndtyp == NODE_NIL) {
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_STR || rhs_node->ndtyp == NODE_STR) {
      printf("[EVALUATION ERROR]: string does not "
             "support this "
             "operator\n");
      node->ndtyp = NODE_NIL;
      return node;
    }
    if (lhs_node->ndtyp == NODE_INT && rhs_node->ndtyp == NODE_INT) {
      node->ndtyp = NODE_INT;
      node->token->ival = lhs_node->token->ival - rhs_node->token->ival;
      return node;
    }
    return node;
  } break;

    //
    //
  case NODE_ASSIGN: {
    if (root->lhs->ndtyp != NODE_IDENTIFIER) {
      printf("[EVALUATION ERROR]: not assignable\n");
      node->ndtyp = NODE_NIL;
      return node;
    }
    Node *rval = Node_eval(root->rhs, mem, var_stack);
    Hashmap_append(hm_stack_first(*var_stack), root->lhs->token->str,
                   rval == NULL ? (Node){.ndtyp = NODE_NIL} : *rval);
    return rval;
  } break;

    //
    //
  case NODE_IDENTIFIER: {
    for (int i = var_stack->used - 1; i > 0; i--) {
      Node *tmp_node = Hashmap_find(&var_stack->data[i], mem, root->token->str);
      if (tmp_node != NULL) {
        return tmp_node;
      }
    }
    Node *gloval_var_node =
        Hashmap_find(var_stack->data, mem, root->token->str);
    return gloval_var_node != NULL ? gloval_var_node : node;
  } break;

    //
    //
  case NODE_COMMA: {
    return Node_eval(root->lhs, mem, var_stack),
           Node_eval(root->rhs, mem, var_stack);
  } break;
  case NODE_INCREMENT: {
    if (root->lhs != NULL && root->rhs != NULL) {
      return node;
    } else if (root->lhs != NULL) {
      Node *val = Node_eval(root->lhs, mem, var_stack);
      if (root->lhs->ndtyp == NODE_NIL) {
        return node;
      }
      if (root->lhs->ndtyp != NODE_IDENTIFIER) {
        val->token->ival++;
        val->token->fval++;
        return val;
      } else if (val->ndtyp != NODE_NIL) {
        node->ndtyp = val->ndtyp;
        node->token->ival = val->token->ival++;
        node->token->fval = val->token->fval++;
        node->token->toktyp = val->token->toktyp;
        Hashmap_append(hm_stack_first(*var_stack), root->lhs->token->str, *val);
        return node;
      }
    } else if (root->rhs != NULL) {
      Node *val = Node_eval(root->rhs, mem, var_stack);
      if (root->rhs->ndtyp == NODE_NIL) {
        return node;
      }
      if (root->rhs->ndtyp != NODE_IDENTIFIER) {
        val->token->ival++;
        val->token->fval++;
        return val;
      } else if (val->ndtyp != NODE_NIL) {
        val->token->ival++;
        val->token->fval++;
        Hashmap_append(hm_stack_first(*var_stack), root->rhs->token->str, *val);
        return val;
      }
    }
  } break;
  case NODE_DECREMENT: {
    if (root->lhs != NULL && root->rhs != NULL) {
      return node;
    } else if (root->lhs != NULL) {
      Node *val = Node_eval(root->lhs, mem, var_stack);
      if (root->lhs->ndtyp == NODE_NIL) {
        return node;
      }
      if (root->lhs->ndtyp != NODE_IDENTIFIER) {
        val->token->ival--;
        val->token->fval--;
        return val;
      } else if (val->ndtyp != NODE_NIL) {
        node->ndtyp = val->ndtyp;
        node->token->ival = val->token->ival--;
        node->token->fval = val->token->fval--;
        node->token->toktyp = val->token->toktyp;
        Hashmap_append(hm_stack_first(*var_stack), root->lhs->token->str, *val);
        return node;
      }
    } else if (root->rhs != NULL) {
      Node *val = Node_eval(root->rhs, mem, var_stack);
      if (root->rhs->ndtyp == NODE_NIL) {
        return node;
      }
      if (root->rhs->ndtyp != NODE_IDENTIFIER) {
        val->token->ival--;
        val->token->fval--;
        return val;
      } else if (val->ndtyp != NODE_NIL) {
        val->token->ival--;
        val->token->fval--;
        Hashmap_append(hm_stack_first(*var_stack), root->rhs->token->str, *val);
        return val;
      }
    }
  } break;
  case NODE_CALL: {
    Hashmap scope = {0};
    Hashmap_init(&scope);
    hm_stack current_scope = {0};
    hm_stack_push(current_scope, scope);
    String fn_name = root->lhs->token->str;
    Node *arg_node = root->rhs;
    Stmt *fn_body = FnHashmap_find(var_stack->fnhashmap, mem, fn_name);
    Node_Arg_List arg_name_list = {0};
    Node_Arg_List arg_list = {0};
    Arg_Node_traverse(fn_body->fn_name_n_arg->rhs, &arg_name_list, mem);
    Arg_Node_traverse(arg_node, &arg_list, mem);
    for (int i = 0; i < arg_list.used; i++) {
      Hashmap_append(current_scope.data, arg_name_list.data[i].token->str,
                     arg_list.data[i]);
    }
    Node *func_return =
        Stmt_interpret(fn_body->fn_body, mem, &current_scope, 1);

    free(scope.items);
    free(current_scope.data);
    return func_return;
    break;
  }

    //
  }

  //
  //
  node->ndtyp = NODE_NIL;
  return node;
}
void Node_eval_print(Node *node) {
  if (!node) {
    // printf("(nil)\n");
    return;
  }
  switch (node->ndtyp) {
  case NODE_INT:
    printf("%ld\n", node->token->ival);
    break;
  case NODE_FLOAT:
    printf("%lf\n", node->token->fval);
    break;
  case NODE_STR:
  case NODE_IDENTIFIER:
    printf("%.*s\n", (int)node->token->str.len, node->token->str.cstr);
    break;
  case NODE_NIL:
    printf("(nil)\n");
    break;
  default:
    break;
  }
}

#define push(xs, x, mem)                                                       \
  do {                                                                         \
    if ((xs).used >= (xs).size) {                                              \
      if ((xs).size == 0)                                                      \
        (xs).size = 2;                                                         \
      else                                                                     \
        (xs).size *= 2;                                                        \
      (xs).data =                                                              \
          region_realloc((xs).data, (xs).used * sizeof(*((xs).data)),          \
                         sizeof(*((xs).data)) * (xs).size, (mem)->workarea);   \
    }                                                                          \
    (xs).data[(xs).used++] = (x);                                              \
  } while (0)

typedef struct {
  String fn_name;
  int occupied;
  Stmt *fn_stmt;
} FnEntry;
struct FnHashmap {
  FnEntry *items;
  size_t used;
  size_t size;
};
void FnHashmap_init(FnHashmap *hm) {
  if (hm == NULL)
    return;
  else
    hm->items = calloc(1, sizeof(FnEntry) * HASH_MAP_BUCKET_SIZE);
  hm->used = 0;
  hm->size = HASH_MAP_BUCKET_SIZE;
}
int FnHashmap_append(FnHashmap *hm, String fn_name, Stmt *fn_stmt) {
  if (hm == NULL) {
    printf("[HASHMAP ERROR]: hashmap is NULL\n");
    return -1;
  }
  unsigned long idx = hash(fn_name) % hm->size;
  for (size_t i = 0; i < hm->size && hm->items[idx].occupied; i++) {
    if (String_equal(hm->items[idx].fn_name, fn_name)) {
      hm->items[idx].fn_name = fn_name;
      hm->items[idx].fn_stmt = fn_stmt;
      hm->items[idx].occupied = 1;
      return (int)idx;
    }
    idx = (idx + 1) % hm->size;
  }
  if (hm->used >= HASH_MAP_BUCKET_SIZE / 2) {
    printf("[HASHMAP ERROR]: hashmap full for variable %.*s\n",
           (int)fn_name.len, fn_name.cstr);
    return -1;
  }
  hm->items[idx].fn_name = fn_name;
  hm->items[idx].fn_stmt = fn_stmt;
  hm->items[idx].occupied = 1;
  hm->used++;
  return (int)idx;
}
Stmt *FnHashmap_find(FnHashmap *hm, Memory *mem, String fn_name) {
  if (hm == NULL) {
    printf("[HASHMAP ERROR]: hashmap is NULL\n");
    return NULL;
  }
  unsigned long idx = hash(fn_name) % hm->size;
  for (size_t i = 0; i < hm->size && hm->items[idx].occupied; i++) {
    if (String_equal(hm->items[idx].fn_name, fn_name)) {
      // return &hm->items[idx].typ_n_val;
      return hm->items[idx].fn_stmt;
    }
    idx = (idx + 1L) % hm->size;
  }
  // printf("[HASHMAP ERROR]: variable %.*s not found\n", (int)var.len,
  // var.cstr);
  return NULL;
}

Stmt *Stmt_block(Token **tokroot, Memory *mem);
Stmt *Stmt_if(Token **tokroot, Memory *mem);
Stmt *Stmt_while(Token **tokroot, Memory *mem);
Stmt *Stmt_expr(Token **tokroot, Memory *mem) {
  Node *expr = pratt_parsing(tokroot, mem, 0);
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  if (expr == NULL)
    return stmt;
  stmt->expr = expr;
  stmt->stmt_type = STMT_EXPR;
  return stmt;
}

Stmt *Stmt_local(Token **tokroot, Memory *mem) {
  Node *expr = pratt_parsing(tokroot, mem, 0);
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  if (expr == NULL)
    return stmt;
  stmt->expr = expr;
  stmt->stmt_type = STMT_LOCAL;
  return stmt;
}

Stmt *Stmt_print(Token **tokroot, Memory *mem) {
  Node *expr = pratt_parsing(tokroot, mem, 0);
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  if (expr == NULL)
    return stmt;
  stmt->expr = expr;
  stmt->stmt_type = STMT_PRINT;
  return stmt;
}

Stmt *Stmt_return(Token **tokroot, Memory *mem) {
  Node *expr = pratt_parsing(tokroot, mem, 0);
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  if (expr == NULL)
    return stmt;
  stmt->expr = expr;
  stmt->stmt_type = STMT_RETURN;
  return stmt;
}

Stmt *Stmt_func(Token **tokroot, Memory *mem) {
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->function);
  *tokroot = (*tokroot)->next; // skip func keyword
  Node *fn_arg = pratt_parsing(tokroot, mem, 0);
  if (*tokroot == NULL) {
    printf("[FUNC STATEMENT PARSING ERROR]: { "
           "expected, get null\n");
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_LCURLY) {
    printf("[FUNC STATEMENT PARSING ERROR]: { "
           "expected, get %.*s\n",
           STRING_PLUG((*tokroot)->str));
    return stmt;
  }
  Stmt *fn_body = Stmt_block(tokroot, mem);
  if (*tokroot == NULL) {
    printf("[FUNC STATEMENT PARSING ERROR]: } "
           "expected, get null\n");
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_RCURLY) {
    printf("[FUNC STATEMENT PARSING ERROR]: } "
           "expected, get %.*s\n",
           STRING_PLUG((*tokroot)->str));
    return stmt;
  }
  *tokroot = (*tokroot)->next; // skip }
  stmt->fn_name_n_arg = fn_arg;
  stmt->fn_body = fn_body;
  stmt->stmt_type = STMT_FUNC;
  return stmt;
}

Stmt *Stmt_block(Token **tokroot, Memory *mem) {
  *tokroot = (*tokroot)->next; // skip {
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  stmt->stmts = region_alloc(sizeof(Stmts), mem->workarea);
  while (*tokroot != NULL && (*tokroot)->toktyp != TOKEN_RCURLY) {
    if ((*tokroot)->toktyp == TOKEN_PRINT) {
      *tokroot = (*tokroot)->next;
      push(*(stmt->stmts), *Stmt_print(tokroot, mem), mem);
    } else if ((*tokroot)->toktyp == TOKEN_LOCAL) {
      *tokroot = (*tokroot)->next;
      push(*(stmt->stmts), *Stmt_local(tokroot, mem), mem);
    } else if ((*tokroot)->toktyp == TOKEN_RETURN) {
      *tokroot = (*tokroot)->next;
      push(*(stmt->stmts), *Stmt_return(tokroot, mem), mem);
    } else if ((*tokroot)->toktyp == TOKEN_IF) {
      push(*(stmt->stmts), *Stmt_if(tokroot, mem), mem);
    } else if ((*tokroot)->toktyp == TOKEN_WHILE) {
      push(*(stmt->stmts), *Stmt_while(tokroot, mem), mem);
    } else if ((*tokroot)->toktyp == TOKEN_FUNC) {
      push(*(stmt->stmts), *Stmt_func(tokroot, mem), mem);
    } else if ((*tokroot)->toktyp == TOKEN_LCURLY) {
      push(*(stmt->stmts), *Stmt_block(tokroot, mem), mem);
      if (*tokroot == NULL) {
        printf("[BLOCK STATEMENT PARSING ERROR]: } "
               "expected, get NULL\n");
        return stmt;
      }
      if ((*tokroot)->toktyp == TOKEN_RCURLY) {
        *tokroot = (*tokroot)->next; // skip }
      }
    } else if (strncmp((*tokroot)->str.cstr, ";", 1) == 0) {
      *tokroot = (*tokroot)->next;
    } else {
      push(*stmt->stmts, *Stmt_expr(tokroot, mem), mem);
    }
  }
  stmt->stmt_type = STMT_BLOCK;
  return stmt;
}

Stmt *Stmt_if(Token **tokroot, Memory *mem) {
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  *tokroot = (*tokroot)->next; // skip if
  Node *ifcond = pratt_parsing(tokroot, mem, 0);
  if (*tokroot == NULL) {
    printf("[IF STATEMENT PARSING ERROR]: { expected, "
           "get null\n");
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_LCURLY) {
    printf("[IF STATEMENT PARSING ERROR]: { expected, "
           "get %.*s\n",
           STRING_PLUG((*tokroot)->str));
    return stmt;
  }
  Stmt *ifstmt = Stmt_block(tokroot, mem);
  if (*tokroot == NULL) {
    printf("[IF STATEMENT PARSING ERROR]: } expected, "
           "get null\n");
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_RCURLY) {
    printf("[IF STATEMENT PARSING ERROR]: } expected, "
           "get %.*s\n",
           STRING_PLUG((*tokroot)->str));
    return stmt;
  }
  *tokroot = (*tokroot)->next; // skip }
  if (*tokroot == NULL) {
    stmt->ifcond = ifcond;
    stmt->ifstmt = ifstmt;
    stmt->stmt_type = STMT_IF;
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_ELSE) {
    stmt->ifcond = ifcond;
    stmt->ifstmt = ifstmt;
    stmt->stmt_type = STMT_IF;
    return stmt;
  }
  *tokroot = (*tokroot)->next; // skip else
  if (*tokroot == NULL) {
    printf("[IF STATEMENT PARSING ERROR]: stmt "
           "expected, get null\n");
    return stmt;
  }
  Stmt *elsestmt = region_alloc(sizeof(Stmt), mem->workarea);
  if ((*tokroot)->toktyp == TOKEN_LCURLY) {
    elsestmt = Stmt_block(tokroot, mem);
    if (*tokroot == NULL) {
      printf("[ELSE STATEMENT PARSING ERROR]: } "
             "expected, get NULL\n");
      return stmt;
    }
    if ((*tokroot)->toktyp == TOKEN_RCURLY) {
      *tokroot = (*tokroot)->next; // skip }
    } else {
      printf("[ELSE STATEMENT PARSING ERROR]: } "
             "expected, get %.*s\n",
             STRING_PLUG((*tokroot)->str));
      return stmt;
    }
  } else if ((*tokroot)->toktyp == TOKEN_IF) {
    elsestmt = Stmt_if(tokroot, mem);
  }
  stmt->ifcond = ifcond;
  stmt->ifstmt = ifstmt;
  stmt->elsestmt = elsestmt;
  stmt->stmt_type = STMT_IF;
  return stmt;
}

Stmt *Stmt_while(Token **tokroot, Memory *mem) {
  Stmt *stmt = region_alloc(sizeof(Stmt), mem->workarea);
  *tokroot = (*tokroot)->next; // skip while
  Node *whilecond = pratt_parsing(tokroot, mem, 0);
  if (*tokroot == NULL) {
    printf("[WHILE STATEMENT PARSING ERROR]: { "
           "expected, get null\n");
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_LCURLY) {
    printf("[WHILE STATEMENT PARSING ERROR]: { "
           "expected, get %.*s\n",
           STRING_PLUG((*tokroot)->str));
    return stmt;
  }
  Stmt *whilestmt = Stmt_block(tokroot, mem);
  if (*tokroot == NULL) {
    printf("[WHILE STATEMENT PARSING ERROR]: } "
           "expected, get null\n");
    return stmt;
  }
  if ((*tokroot)->toktyp != TOKEN_RCURLY) {
    printf("[WHILE STATEMENT PARSING ERROR]: } "
           "expected, get %.*s\n",
           STRING_PLUG((*tokroot)->str));
    return stmt;
  }
  *tokroot = (*tokroot)->next; // skip }
  stmt->whilecond = whilecond;
  stmt->whilestmt = whilestmt;
  stmt->stmt_type = STMT_WHILE;
  return stmt;
}

Stmts Stmt_parse(Token **tokroot, Memory *mem) {
  Stmts prog = {0};
  while (*tokroot != NULL) {
    if ((*tokroot)->toktyp == TOKEN_PRINT) {
      // print EXPR;
      *tokroot = (*tokroot)->next;
      Stmt *stmt = Stmt_print(tokroot, mem);
      if (stmt->stmt_type == STMT_NIL) {
        printf("[PRINT STATEMENT PARSING ERROR]: nil "
               "stmt returned\n");
        return (Stmts){0};
      }
      if (*tokroot == NULL) {
        printf("[PRINT STATEMENT PARSING ERROR]: ; "
               "expected, get null\n");
        return (Stmts){0};
      }
      if (String_cmp((*tokroot)->str, (String){.cstr = ";", .len = 1}) != 0) {
        printf("[PRINT STATEMENT PARSING ERROR]: ; "
               "expected, get %.*s\n",
               STRING_PLUG((*tokroot)->str));
        return (Stmts){0};
      }
      push(prog, *stmt, mem);

    } else if ((*tokroot)->toktyp == TOKEN_LOCAL) {
      // local EXPR;
      *tokroot = (*tokroot)->next;
      Stmt *stmt = Stmt_local(tokroot, mem);
      if (stmt->stmt_type == STMT_NIL) {
        printf("[LOCAL STATEMENT PARSING ERROR]: nil "
               "stmt returned\n");
        return (Stmts){0};
      }
      if (*tokroot == NULL) {
        printf("[LOCAL STATEMENT PARSING ERROR]: ; "
               "expected, get null\n");
        return (Stmts){0};
      }
      if (String_cmp((*tokroot)->str, (String){.cstr = ";", .len = 1}) != 0) {
        printf("[LOCAL STATEMENT PARSING ERROR]: ; "
               "expected, get %.*s\n",
               STRING_PLUG((*tokroot)->str));
        return (Stmts){0};
      }
      push(prog, *stmt, mem);

    } else if ((*tokroot)->toktyp == TOKEN_RETURN) {
      // return EXPR;
      *tokroot = (*tokroot)->next;
      Stmt *stmt = Stmt_return(tokroot, mem);
      if (stmt->stmt_type == STMT_NIL) {
        printf("[RETURN STATEMENT PARSING ERROR]: nil "
               "stmt returned\n");
        return (Stmts){0};
      }
      if (*tokroot == NULL) {
        printf("[RETURN STATEMENT PARSING ERROR]: ; "
               "expected, get null\n");
        return (Stmts){0};
      }
      if (String_cmp((*tokroot)->str, (String){.cstr = ";", .len = 1}) != 0) {
        printf("[RETURN STATEMENT PARSING ERROR]: ; "
               "expected, get %.*s\n",
               STRING_PLUG((*tokroot)->str));
        return (Stmts){0};
      }
      push(prog, *stmt, mem);

    } else if ((*tokroot)->toktyp == TOKEN_LCURLY) {
      // { STMTS }
      push(prog, *Stmt_block(tokroot, mem), mem);
      if (*tokroot == NULL) {
        printf("[BLOCK STATEMENT PARSING ERROR]: } "
               "expected, get NULL\n");
        return (Stmts){0};
      }
      if ((*tokroot)->toktyp == TOKEN_RCURLY) {
        *tokroot = (*tokroot)->next; // skip }
      } else {
        printf("[BLOCK STATEMENT PARSING ERROR]: } "
               "expected, get %.*s\n",
               STRING_PLUG((*tokroot)->str));
        return (Stmts){0};
      }
    } else if (strncmp((*tokroot)->str.cstr, ";", 1) == 0) {
      *tokroot = (*tokroot)->next;
    } else if ((*tokroot)->toktyp == TOKEN_IF) {
      // if (EXPR) {STMT[S]}
      // else [if] {STMT[s]}
      // in if statement, {} is required for
      // convenience
      Stmt *stmt = Stmt_if(tokroot, mem);
      if (stmt->stmt_type == STMT_NIL) {
        printf("[IF STATEMENT PARSING ERROR]: nil "
               "stmt returned\n");
        return (Stmts){0};
      }
      push(prog, *stmt, mem);

    } else if ((*tokroot)->toktyp == TOKEN_WHILE) {
      // if (EXPR) {STMT[S]}
      // else [if] {STMT[s]}
      // in if statement, {} is required for
      // convenience
      Stmt *stmt = Stmt_while(tokroot, mem);
      if (stmt->stmt_type == STMT_NIL) {
        printf("[WHILE STATEMENT PARSING ERROR]: nil "
               "stmt returned\n");
        return (Stmts){0};
      }
      push(prog, *stmt, mem);

    } else if ((*tokroot)->toktyp == TOKEN_FUNC) {
      // func (EXPR) {STMT[S]}
      Stmt *stmt = Stmt_func(tokroot, mem);
      if (stmt->stmt_type == STMT_NIL) {
        printf("[FUNC STATEMENT PARSING ERROR]: nil "
               "stmt returned\n");
        return (Stmts){0};
      }
      push(prog, *stmt, mem);

    } else {
      Stmt *stmt = Stmt_expr(tokroot, mem);
      if (*tokroot == NULL) {
        printf("[EXPR STATEMENT PARSING ERROR]: ; "
               "expected, get null\n");
        return (Stmts){0};
      }
      if (String_cmp((*tokroot)->str, (String){.cstr = ";", .len = 1}) != 0) {
        printf("[EXPR STATEMENT PARSING ERROR]: ; "
               "expected, get %.*s\n",
               STRING_PLUG((*tokroot)->str));
        return (Stmts){0};
      }
      push(prog, *stmt, mem);
    }
  }
  return prog;
}

void Stmt_print_stmt(Stmt stmt, int level, int detail) {
  switch (stmt.stmt_type) {
  case STMT_NIL:
    printf("#%*s#NIL STMT\n", level, "");
    break;
  case STMT_PRINT:
    printf("#%*s#PRINT STMT\n", level, "");
    break;
  case STMT_RETURN:
    printf("#%*s#RETURN STMT\n", level, "");
    break;
  case STMT_EXPR:
    printf("#%*s#EXPR STMT\n", level, "");
    break;
  case STMT_LOCAL:
    printf("#%*s#LOCAL STMT\n", level, "");
    break;
  case STMT_IF:
    printf("#%*s#IF COND\n", level, "");
    Node_print(stmt.ifcond, 1 + level);
    printf("#%*s#IF STMT\n", level + 1, "");
    Stmt_print_stmt(*stmt.ifstmt, level + 2, detail);
    if (stmt.elsestmt != NULL) {
      printf("#%*s#ELSE STMT\n", level + 1, "");
      Stmt_print_stmt(*stmt.elsestmt, level + 2, detail);
    }
    break;
  case STMT_WHILE:
    printf("#%*s#WHILE COND\n", level, "");
    Node_print(stmt.whilecond, 1 + level);
    printf("#%*s#WHILE STMT\n", level + 1, "");
    Stmt_print_stmt(*stmt.whilestmt, level + 2, detail);
    break;
  case STMT_FUNC:
    printf("#%*s#FUNC NAME & ARG\n", level, "");
    Node_print(stmt.fn_name_n_arg, 1 + level);
    printf("#%*s#FUNC BODY\n", level + 1, "");
    Stmt_print_stmt(*stmt.fn_body, level + 2, detail);
    break;
  case STMT_BLOCK:
    printf("#%*s#BLOCK STMT\n", level, "");
    for (size_t i = 0; i < stmt.stmts->used; i++) {
      Stmt_print_stmt(stmt.stmts->data[i], level + 1, detail);
    }
    break;
  }
  if (detail == 0) {
    Node_print(stmt.expr, 1 + level);
  } else if (detail == 1) {
    Node_print_detail(stmt.expr, 1 + level);
  }
}

void Stmt_print_program(Stmts prog, int detail) {
  for (size_t i = 0; i < prog.used; i++) {
    Stmt_print_stmt(prog.data[i], 0, detail);
  }
}

Node *Stmt_interpret_program(
    Stmts prog, Memory *mem, hm_stack *var_stack,
    int depth); // NOTE: add this depth arg to determine when it's okay to free
                // throwaway arena, becuase interleaved recursive function call
                // makes memory tangled. when depth is 0, it's okay to free
Node *Stmt_interpret(Stmt *stmt, Memory *mem, hm_stack *var_stack, int depth) {
  Node *node = region_alloc(sizeof(Node), mem->throwaway);
  node->token = region_alloc(sizeof(Token), mem->throwaway);
  if (stmt == NULL) {
    return node;
  }
  switch (stmt->stmt_type) {
  case STMT_EXPR:
    Node_eval(stmt->expr, mem, var_stack);
    break;
  case STMT_PRINT:
    Node_eval_print(Node_eval(stmt->expr, mem, var_stack));
    break;
  case STMT_RETURN:
    return Node_eval(stmt->expr, mem, var_stack); // NOTE: to cascading return
    break;
  case STMT_LOCAL:
    // construct a hm_stack variable what only has the last hashmap in the
    // var_stack
    hm_stack current_scope = {0};
    current_scope.size = 1;
    current_scope.used = 1;
    Hashmap *global_stack = hm_stack_last(*var_stack);
    current_scope.data = global_stack;
    Node_eval(stmt->expr, mem, &current_scope);
    break;
  case STMT_IF:
    if (Node_eval(stmt->ifcond, mem, var_stack)->token->ival > 0) {
      Node *return_node =
          Stmt_interpret(stmt->ifstmt, mem, var_stack, depth + 1);
      if (return_node->ndtyp != NODE_NIL)
        return return_node;
    } else {
      Node *return_node =
          Stmt_interpret(stmt->elsestmt, mem, var_stack, depth + 1);
      if (return_node->ndtyp != NODE_NIL)
        return return_node;
    }
    break;
  case STMT_FUNC:
    if (stmt->fn_name_n_arg->lhs->ndtyp != NODE_IDENTIFIER) {
      printf("[STMT INTERPRET ERROR]: func name invalid\n");
      return node;
    }
    int idx = FnHashmap_append(var_stack->fnhashmap,
                               stmt->fn_name_n_arg->lhs->token->str, stmt);
    if (idx < 0) {
      return node;
    }
    break;
  case STMT_WHILE:
    while (Node_eval(stmt->whilecond, mem, var_stack)->token->ival > 0) {
      Node *return_node =
          Stmt_interpret(stmt->whilestmt, mem, var_stack, depth + 1);
      if (return_node->ndtyp != NODE_NIL)
        return return_node;
    }
    break;
  case STMT_BLOCK:
    Hashmap scope = {0};
    Hashmap_init(&scope);
    hm_stack_push(*var_stack, scope);
    Node *return_node =
        Stmt_interpret_program(*stmt->stmts, mem, var_stack, depth + 1);
    free(hm_stack_last(*var_stack)->items);
    hm_stack_pop(*var_stack);
    if (return_node->ndtyp != NODE_NIL)
      return return_node;
    break;
  }
  return node;
}

Node *Stmt_interpret_program(Stmts prog, Memory *mem, hm_stack *var_stack,
                             int depth) {
  for (size_t i = 0; i < prog.used; i++) {
    Node *res = Stmt_interpret(&prog.data[i], mem, var_stack, depth);
    if (res->ndtyp != NODE_NIL)
      return res;
    else if (depth == 0) {
      mem->throwaway->used = 0;
    }
  }
  Node *node = region_alloc(sizeof(Node), mem->throwaway);
  node->token = region_alloc(sizeof(Token), mem->throwaway);
  return node;
}

int main(int argc, char **argv) {
  if (argc == 1) {
    puts("Usage: ./ditto [flag] arg");
    printf("%-*stest expression parser, input is a string\n"
           "%-*stest statement parser, input is a string\n"
           "%-*sinterpret a file\n"
           "%-*sinteractive mode (expression)\n",
           16, "--expr-parser", 16, "--stmt-parser", 16, "-f", 16, "-i");
    return 0;
  }
  Region workarea = {0};
  region_init(&workarea, REIGON_INIT_SIZE);
  Region bytes = {0};
  region_init(&bytes, REIGON_INIT_SIZE);
  Region throwaway = {0};
  region_init(&throwaway, REIGON_INIT_SIZE);
  Region function = {0};
  region_init(&function, REIGON_INIT_SIZE);
  Memory mem = {0};
  mem.workarea = &workarea;
  mem.bytes = &bytes;
  mem.throwaway = &throwaway;
  mem.function = &function;
  Hashmap global_var = {0};
  FnHashmap fnhashmap = {0};
  Hashmap_init(&global_var);
  FnHashmap_init(&fnhashmap);
  hm_stack var_stack = {0};
  var_stack.fnhashmap = &fnhashmap;
  hm_stack_push(var_stack, global_var);

  argc++;
  argv++;
  while (*argv) {
    if (strncmp("--expr-parser", *argv, strlen(*argv)) == 0) {
      Token *root = tokenize(argv[1], &mem);
      // Token_print(root);
      Token *tmp = root;
      Node *ast = pratt_parsing(&tmp, &mem, 0);
      Node_print(ast, 1);
      region_free(mem.bytes);
      region_free(mem.workarea);
      region_free(mem.throwaway);
      region_free(mem.function);
      free(var_stack.data);
      free(global_var.items);
      free(var_stack.fnhashmap->items);
      return 0;
    } else if (strncmp("--stmt-parser", *argv, strlen(*argv)) == 0) {
      Token *root = tokenize(argv[1], &mem);
      // Token_print(root);
      Token *tmp = root;
      Stmts stmts = Stmt_parse(&tmp, &mem);
      Stmt_print_program(stmts, 0);
      region_free(mem.bytes);
      region_free(mem.workarea);
      region_free(mem.throwaway);
      region_free(mem.function);
      free(var_stack.data);
      free(global_var.items);
      free(var_stack.fnhashmap->items);
      return 0;
    } else if (strncmp("-f", *argv, strlen(*argv)) == 0) {
      int fd = open(argv[1], O_RDONLY);
      if (fd < 0) {
        perror("[COMMAND LINE ARG ERROR]");
        exit(1);
      }
      struct stat statbuf = {0};
      int ok = fstat(fd, &statbuf);
      if (ok < 0) {
        perror("[COMMAND LINE ARG ERROR]");
        exit(1);
      }
      char buf[statbuf.st_size + 1];
      memset(buf, 0, (uint64_t)statbuf.st_size + 1);
      assert(read(fd, buf, (uint64_t)statbuf.st_size) >= 0);
      Token *root = tokenize(buf, &mem);
      Token_print(root);
      Token *tmp = root;
      Stmts stmts = Stmt_parse(&tmp, &mem);
      Stmt_print_program(stmts, 1);
      Node *return_node = Stmt_interpret_program(stmts, &mem, &var_stack, 0);
      int return_code = return_node->token->ival;
      printf("workarea region usage: %zu (bytes) %zu%%\n", mem.workarea->used,
             mem.workarea->used * 100 / (REIGON_INIT_SIZE));
      printf("bytes region usage: %zu (bytes) %zu%%\n", mem.bytes->used,
             mem.bytes->used * 100 / (REIGON_INIT_SIZE));
      printf("throwaway region usage: %zu (bytes) %zu%%\n", mem.throwaway->used,
             mem.throwaway->used * 100 / (REIGON_INIT_SIZE));
      printf("function region usage: %zu (bytes) %zu%%\n", mem.function->used,
             mem.function->used * 100 / (REIGON_INIT_SIZE));
      region_free(mem.bytes);
      region_free(mem.workarea);
      region_free(mem.throwaway);
      region_free(mem.function);
      free(var_stack.data);
      free(global_var.items);
      free(var_stack.fnhashmap->items);
      return return_code;
    } else if (strncmp("-i", *argv, strlen(*argv)) == 0) {
      break;
    }
  }

  Token *root = tokenize("\"Welcome to this tree-walker style "
                         "interpreter\"",
                         &mem);
  // Token_print(root);
  Token *tmp = root;
  Node *ast = pratt_parsing(&tmp, &mem, 0);
  Node_eval_print(Node_eval(ast, &mem, &var_stack));
  if (argc == 4) {
  }

  char *command = NULL;
  while (1) {
    char *prompt = "> ";
    command = readline(prompt);
    if (!command) {
      break;
    }
    if (command && *command)
      add_history(command);
    if (strcasecmp(command, "exit") == 0 || strcasecmp(command, "quit") == 0) {
      free(command);
      break;
    }

    Token *root = tokenize(command, &mem);
    Token_print(root);
    Node *ast = {0};
    if (root != NULL)
      ast = pratt_parsing(&root, &mem, 0);
    if (root != NULL) {
      // should only be used here
      printf("[PARSING ERROR]: token not fully consumed\n");
      free(command);
      continue;
    }
    Node_print_detail(ast, 1);
    if (ast != NULL) {
      Node_eval_print(Node_eval(ast, &mem, &var_stack));
    }
    free(command);
    printf("Mem region usage: %zu (bytes) %zu%%\n", mem.workarea->used,
           mem.workarea->used * 100 / (REIGON_INIT_SIZE));
    region_free(mem.workarea);
    region_init(mem.workarea, REIGON_INIT_SIZE);
    region_free(mem.throwaway);
    region_init(mem.throwaway, REIGON_INIT_SIZE);
  }
  printf("workarea region usage: %zu (bytes) %zu%%\n", mem.workarea->used,
         mem.workarea->used * 100 / (REIGON_INIT_SIZE));
  printf("bytes region usage: %zu (bytes) %zu%%\n", mem.bytes->used,
         mem.bytes->used * 100 / (REIGON_INIT_SIZE));
  region_free(mem.bytes);
  region_free(mem.workarea);
  region_free(mem.throwaway);
  region_free(mem.function);
  free(var_stack.data);
  free(var_stack.fnhashmap->items);
  free(global_var.items);

  return 0;
}
