#!/bin/bash
echo "CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(32), age INTEGER NOT NULL);"
for i in $(seq 1 50); do
    echo "INSERT INTO users VALUES ($i, 'user$i', $((20 + i % 40)));"
done
echo "SELECT * FROM users WHERE id = 25;"
echo "SELECT * FROM users WHERE age = 22;"
for i in $(seq 1 10); do
    echo "DELETE FROM users WHERE id = $i;"
done
echo "SELECT * FROM users;"
for i in $(seq 11 15); do
    echo "UPDATE users SET age = 99 WHERE id = $i;"
done
echo "SELECT * FROM users WHERE age = 99;"
echo ".exit"
