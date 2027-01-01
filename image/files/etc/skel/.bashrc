case $- in *i*) ;; *) return ;; esac
alias ls='ls --color=auto' ll='ls -lh' grep='grep --color=auto'
PS1='\[\e[1;31m\]\w\[\e[0m\] > '
