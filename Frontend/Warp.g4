grammar Warp;

program
    : declaration+ EOF
    ;

declaration
    : 'const' IDENT '=' expression ';'                            # ScalarConstantDecl
    | 'const' IDENT ':' arrayType '=' '[' argumentList ','? ']' ';' # ArrayConstantDecl
    | 'fn' IDENT '(' parameterList? ')' block                      # FunctionDecl
    ;

arrayType
    : '[' (INTEGER | IDENT) ']'
    ;

parameterList
    : parameter (',' parameter)*
    ;

parameter
    : IDENT (':' 'ref' writable='mut'? arrayType)?
    ;

block
    : '{' statement* '}'
    ;

statement
    : 'let' writable='mut'? IDENT '=' expression ';'          # ScalarBindingStmt
    | 'let' 'mut' IDENT ':' arrayType ';'                     # ArrayBindingStmt
    | place '=' expression ';'                               # AssignStmt
    | call ';'                                               # CallStmt
    | 'if' expression block ('else' block)?                   # IfStmt
    | 'for' IDENT 'in' lower=expression rangeOperator upper=expression block
                                                             # ForStmt
    | 'return' expression? ';'                               # ReturnStmt
    ;

rangeOperator
    : '..'
    | '..='
    ;

place
    : IDENT ('[' expression ']')?
    ;

call
    : IDENT '(' argumentList? ')'
    ;

argumentList
    : expression (',' expression)*
    ;

// Each binary precedence level uses left recursion to group operators left to right.
expression
    : logicalOrExpression
    ;

logicalOrExpression
    : logicalOrExpression '||' logicalAndExpression
    | logicalAndExpression
    ;

logicalAndExpression
    : logicalAndExpression '&&' comparisonExpression
    | comparisonExpression
    ;

comparisonExpression
    : bitwiseOrExpression (op=('==' | '!=' | '<' | '<=' | '>' | '>=') bitwiseOrExpression)?
    ;

bitwiseOrExpression
    : bitwiseOrExpression '|' shiftExpression
    | shiftExpression
    ;

shiftExpression
    : shiftExpression op=('<<' | '>>') additiveExpression
    | additiveExpression
    ;

additiveExpression
    : additiveExpression op=('+' | '-') multiplicativeExpression
    | multiplicativeExpression
    ;

multiplicativeExpression
    : multiplicativeExpression op=('*' | '/' | '%') unaryExpression
    | unaryExpression
    ;

unaryExpression
    : op=('-' | '!') unaryExpression
    | primaryExpression
    ;

primaryExpression
    : INTEGER                           # IntegerLiteral
    | ('true' | 'false')                 # BooleanLiteral
    | place                             # PlaceExpr
    | call                              # CallExpr
    | '(' expression ')'                # ParenthesizedExpr
    ;

IDENT
    : [a-zA-Z_] [a-zA-Z_0-9]*
    ;

INTEGER
    : '0' [xX] [0-9a-fA-F]+
    | [0-9]+
    ;

LINE_COMMENT
    : '//' ~[\r\n]* -> skip
    ;

WS
    : [ \t\r\n]+ -> skip
    ;
