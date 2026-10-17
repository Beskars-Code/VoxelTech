//! Formulas: small arithmetic written as text in animation files, such as
//! `30 * wave(stride)`. Each is parsed and its names checked when the file
//! loads, then evaluated every frame against a list of values.

use std::f64::consts::PI;

/// A checked formula. Its names were turned into positions in the values it is evaluated with.
#[derive(Clone)]
pub struct Formula(Expr);

#[derive(Clone)]
enum Expr {
    Number(f64),
    Value(usize),
    Negate(Box<Expr>),
    Binary(Operator, Box<Expr>, Box<Expr>),
    Call(Function, Vec<Expr>),
}

#[derive(Clone, Copy)]
enum Operator {
    Add,
    Subtract,
    Multiply,
    Divide,
}

impl Operator {
    /// Dividing by zero gives 0, so a formula never turns a part into nothing.
    fn apply(self, left: f64, right: f64) -> f64 {
        match self {
            Operator::Add => left + right,
            Operator::Subtract => left - right,
            Operator::Multiply => left * right,
            Operator::Divide => if right == 0.0 { 0.0 } else { left / right },
        }
    }
}

type Function = fn(&[f64]) -> f64;

/// Every function, as formulas name it, with how many arguments it takes.
const FUNCTIONS: [(&str, Function, usize); 11] = [
    ("sin", |args| args[0].sin(), 1),
    ("cos", |args| args[0].cos(), 1),
    ("abs", |args| args[0].abs(), 1),
    ("sqrt", |args| args[0].max(0.0).sqrt(), 1),
    ("min", |args| args[0].min(args[1]), 2),
    ("max", |args| args[0].max(args[1]), 2),
    ("clamp", |args| args[0].clamp(args[1].min(args[2]), args[2].max(args[1])), 3),
    ("lerp", |args| args[0] + (args[1] - args[0]) * args[2], 3),
    // One full swing per 1: wave(stride) goes up, down and back once per stride.
    ("wave", |args| (args[0] * 2.0 * PI).sin(), 1),
    ("frac", |args| args[0] - args[0].floor(), 1),
    // Eases 0 to 1 in and out, flat outside: smooth(2 * x) rises over the first half.
    ("smooth", |args| {
        let x = args[0].clamp(0.0, 1.0);
        x * x * (3.0 - 2.0 * x)
    }, 1),
];

impl Formula {
    /// A formula that is always `value`.
    pub(crate) fn constant(value: f64) -> Self {
        Self(Expr::Number(value))
    }

    /// Parses `text`. A name is `pi` or one of `names`, which become positions in the values `evaluate` takes.
    pub(crate) fn parse(text: &str, names: &[&str]) -> Result<Self, String> {
        let parse = || {
            let tokens = tokenize(text)?;
            let mut parser = Parser { tokens: &tokens, at: 0, names };
            let expr = parser.sum()?;
            match parser.peek() {
                None => Ok(Self(expr)),
                Some(token) => Err(format!("unexpected {} after a complete formula", token.describe())),
            }
        };
        parse().map_err(|message: String| format!("formula '{text}': {message}"))
    }

    /// The formula's value, with each name standing for the value at its position.
    pub fn evaluate(&self, values: &[f64]) -> f64 {
        evaluate(&self.0, values)
    }
}

fn evaluate(expr: &Expr, values: &[f64]) -> f64 {
    match expr {
        Expr::Number(value) => *value,
        Expr::Value(index) => values[*index],
        Expr::Negate(inner) => -evaluate(inner, values),
        Expr::Binary(operator, left, right) => operator.apply(evaluate(left, values), evaluate(right, values)),
        Expr::Call(function, args) => {
            let mut evaluated = [0.0; 3];
            for (slot, arg) in evaluated.iter_mut().zip(args) {
                *slot = evaluate(arg, values);
            }
            function(&evaluated[..args.len()])
        }
    }
}

#[derive(Clone, PartialEq)]
enum Token {
    Number(f64),
    Name(String),
    Symbol(char),
}

impl Token {
    fn describe(&self) -> String {
        match self {
            Token::Number(value) => format!("number {value}"),
            Token::Name(name) => format!("name '{name}'"),
            Token::Symbol(symbol) => format!("'{symbol}'"),
        }
    }
}

fn tokenize(text: &str) -> Result<Vec<Token>, String> {
    let mut tokens = Vec::new();
    let mut chars = text.char_indices().peekable();
    while let Some(&(start, first)) = chars.peek() {
        if first.is_whitespace() {
            chars.next();
            continue;
        }
        if "+-*/(),".contains(first) {
            tokens.push(Token::Symbol(first));
            chars.next();
            continue;
        }
        let word = |c: char| if first.is_ascii_digit() || first == '.' { c.is_ascii_digit() || c == '.' } else { c.is_ascii_alphanumeric() || c == '_' };
        if !word(first) {
            return Err(format!("'{first}' is not part of a formula (use numbers, names, + - * / and parentheses)"));
        }
        let mut end = start;
        while let Some(&(at, c)) = chars.peek().filter(|(_, c)| word(*c)) {
            end = at + c.len_utf8();
            chars.next();
        }
        tokens.push(token_of(&text[start..end])?);
    }
    Ok(tokens)
}

fn token_of(word: &str) -> Result<Token, String> {
    if !word.starts_with(|c: char| c.is_ascii_digit() || c == '.') {
        return Ok(Token::Name(word.to_string()));
    }
    word.parse().map(Token::Number).map_err(|_| format!("'{word}' is not a number"))
}

/// Recursive descent: a sum of products of signed atoms.
struct Parser<'a> {
    tokens: &'a [Token],
    at: usize,
    names: &'a [&'a str],
}

impl Parser<'_> {
    fn peek(&self) -> Option<&Token> {
        self.tokens.get(self.at)
    }

    fn next(&mut self) -> Option<Token> {
        let token = self.tokens.get(self.at).cloned();
        self.at += 1;
        token
    }

    fn eat(&mut self, symbol: char) -> bool {
        let found = self.peek() == Some(&Token::Symbol(symbol));
        if found {
            self.at += 1;
        }
        found
    }

    fn sum(&mut self) -> Result<Expr, String> {
        let mut expr = self.product()?;
        loop {
            let operator = if self.eat('+') {
                Operator::Add
            } else if self.eat('-') {
                Operator::Subtract
            } else {
                return Ok(expr);
            };
            expr = Expr::Binary(operator, Box::new(expr), Box::new(self.product()?));
        }
    }

    fn product(&mut self) -> Result<Expr, String> {
        let mut expr = self.signed()?;
        loop {
            let operator = if self.eat('*') {
                Operator::Multiply
            } else if self.eat('/') {
                Operator::Divide
            } else {
                return Ok(expr);
            };
            expr = Expr::Binary(operator, Box::new(expr), Box::new(self.signed()?));
        }
    }

    fn signed(&mut self) -> Result<Expr, String> {
        if self.eat('-') {
            return Ok(Expr::Negate(Box::new(self.signed()?)));
        }
        self.atom()
    }

    fn atom(&mut self) -> Result<Expr, String> {
        match self.next().ok_or("the formula ends too early")? {
            Token::Number(value) => Ok(Expr::Number(value)),
            Token::Name(name) => self.named(&name),
            Token::Symbol('(') => self.group(),
            token => Err(format!("expected a number, a name or '(', found {}", token.describe())),
        }
    }

    /// A name: a function when a '(' follows it, otherwise a value.
    fn named(&mut self, name: &str) -> Result<Expr, String> {
        if self.peek() == Some(&Token::Symbol('(')) {
            return self.call(name);
        }
        self.value(name)
    }

    /// What follows a '(', up to its ')'.
    fn group(&mut self) -> Result<Expr, String> {
        let inner = self.sum()?;
        if !self.eat(')') {
            return Err("a '(' is never closed".to_string());
        }
        Ok(inner)
    }

    fn value(&self, name: &str) -> Result<Expr, String> {
        if name == "pi" {
            return Ok(Expr::Number(PI));
        }
        match self.names.iter().position(|known| *known == name) {
            Some(index) => Ok(Expr::Value(index)),
            None => Err(format!("unknown name '{name}', known: pi, {}", self.names.join(", "))),
        }
    }

    fn call(&mut self, name: &str) -> Result<Expr, String> {
        let Some(&(_, function, arity)) = FUNCTIONS.iter().find(|(known, _, _)| *known == name) else {
            let known: Vec<&str> = FUNCTIONS.iter().map(|(known, _, _)| *known).collect();
            return Err(format!("unknown function '{name}', known: {}", known.join(", ")));
        };
        self.eat('(');
        let mut args = vec![self.sum()?];
        while self.eat(',') {
            args.push(self.sum()?);
        }
        if !self.eat(')') {
            return Err(format!("'{name}(' is never closed"));
        }
        if args.len() != arity {
            return Err(format!("'{name}' takes {arity} argument(s), found {}", args.len()));
        }
        Ok(Expr::Call(function, args))
    }
}
