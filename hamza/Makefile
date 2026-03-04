NAME    = webserv

CXX     = g++
CXXFLAGS = -std=c++98 -Wall -Wextra -Werror -I include

SRC_DIRS = core http logic

SRCS    = $(wildcard $(addsuffix /*.cpp, $(SRC_DIRS)))
OBJS    = $(SRCS:.cpp=.o)

all: $(NAME)

$(NAME): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re
